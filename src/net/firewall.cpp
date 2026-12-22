// [sa] See firewall.h.
#include "net/firewall.h"

#include "net/udp.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <netfw.h>
#include <oleauto.h>
#include <shellapi.h>
#endif

#include <atomic>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace sa_net
{
    namespace
    {
        // Windows compares paths without regard to case; letters outside English are compared as they are
        bool samePath(const std::string &a, const std::string &b)
        {
            const auto plain = [](char c) { return c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
            if (a.size() != b.size())
                return false;
            for (size_t i = 0; i < a.size(); ++i)
                if (plain(a[i]) != plain(b[i]))
                    return false;
            return true;
        }
        bool anyPort(const std::string &ports) { return ports.empty() || ports == "*"; }
        bool hasPort(const std::string &ports, int port)
        {
            for (size_t at = 0; at < ports.size();)
            {
                const size_t end = std::min(ports.find(',', at), ports.size());
                const std::string one = ports.substr(at, end - at);
                const int from = std::atoi(one.c_str());
                const size_t dash = one.find('-');
                if (from > 0 && port >= from && port <= (dash == std::string::npos ? from : std::atoi(one.c_str() + dash + 1)))
                    return true;
                at = end + 1;
            }
            return false;
        }
    }

    Firewall judgeFirewall(const std::vector<FirewallRule> &rules, const std::vector<FirewallProfile> &now, const std::string &program, int port)
    {
        int open = 0, blocked = 0, silent = 0;
        // Windows has asked once a rule of ours exists (its question ticks "private" only): a network without a rule then blocks, it is not "not asked"
        bool asked = false;
        for (const FirewallRule &r : rules)
            asked = asked || (!r.program.empty() && (r.protocol == 17 || r.protocol == 256) && samePath(r.program, program));
        for (const FirewallProfile &p : now)
        {
            bool allow = !p.on || p.opensAll, block = false;
            for (const FirewallRule &r : rules)
            {
                if (!(r.profiles & p.bit) || (r.protocol != 17 && r.protocol != 256))
                    continue;
                // a rule for every program counts only with the port in it: without one it is an app of the Store's, which is not told here
                const bool ours = r.program.empty() ? !anyPort(r.ports) && hasPort(r.ports, port) : samePath(r.program, program) && (anyPort(r.ports) || hasPort(r.ports, port));
                if (ours)
                    (r.allow ? allow : block) = true;
            }
            if (p.on && (block || p.blocksAll)) // a block wins over every permission
                ++blocked;
            else if (!allow && asked)
                ++blocked;
            else
                ++(allow ? open : silent);
        }
        if (now.empty())
            return Firewall::Unknown;
        return blocked ? open ? Firewall::Partly : Firewall::Blocked : silent ? Firewall::NotAsked : Firewall::Open;
    }

    Firewall askFirewall(uint16_t port, int limitMs, const std::function<Firewall()> &read)
    {
        using Clock = std::chrono::steady_clock;
        Firewall f = read();
        Udp socket;
        std::string why;
        if (f != Firewall::NotAsked || !socket.listen({0, port}, why))
            return f;
        const auto end = Clock::now() + std::chrono::milliseconds(limitMs);
        for (auto look = Clock::now() + std::chrono::milliseconds(500); f == Firewall::NotAsked && Clock::now() < end;)
        {
            uint8_t unread[64];
            Address from;
            (void)socket.receive(unread, sizeof unread, from);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            if (Clock::now() >= look)
                f = read(), look = Clock::now() + std::chrono::milliseconds(500);
        }
        return f;
    }

#if defined(_WIN32)
    namespace
    {
        std::string utf8Of(const wchar_t *w)
        {
            if (!w)
                return {};
            std::string s(static_cast<size_t>(std::max(1, WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr))), '\0');
            WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), static_cast<int>(s.size()), nullptr, nullptr);
            s.resize(s.find('\0') == std::string::npos ? s.size() : s.find('\0'));
            return s;
        }
        template <class T> struct Com // released at the end
        {
            T *p = nullptr;
            ~Com()
            {
                if (p)
                    p->Release();
            }
            T *operator->() const { return p; }
        };
        struct Text
        {
            BSTR s = nullptr;
            ~Text() { SysFreeString(s); }
        };
        bool readRules(std::vector<FirewallRule> &rules, std::vector<FirewallProfile> &now)
        {
            Com<INetFwPolicy2> policy;
            if (FAILED(CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER, __uuidof(INetFwPolicy2), reinterpret_cast<void **>(&policy.p))))
                return false;
            long current = 0;
            if (FAILED(policy->get_CurrentProfileTypes(&current)))
                return false;
            for (const NET_FW_PROFILE_TYPE2 bit : {NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC})
            {
                if (!(current & bit))
                    continue;
                VARIANT_BOOL on = VARIANT_TRUE, all = VARIANT_FALSE;
                NET_FW_ACTION usual = NET_FW_ACTION_BLOCK;
                if (FAILED(policy->get_FirewallEnabled(bit, &on)) || FAILED(policy->get_BlockAllInboundTraffic(bit, &all)) || FAILED(policy->get_DefaultInboundAction(bit, &usual)))
                    return false;
                now.push_back({static_cast<int>(bit), on != VARIANT_FALSE, all != VARIANT_FALSE, usual == NET_FW_ACTION_ALLOW});
            }
            Com<INetFwRules> list;
            Com<IUnknown> unknown;
            Com<IEnumVARIANT> each;
            if (FAILED(policy->get_Rules(&list.p)) || FAILED(list->get__NewEnum(&unknown.p)) || FAILED(unknown->QueryInterface(__uuidof(IEnumVARIANT), reinterpret_cast<void **>(&each.p))))
                return false;
            for (;;)
            {
                VARIANT v;
                VariantInit(&v);
                ULONG got = 0;
                if (each->Next(1, &v, &got) != S_OK || !got)
                    break;
                Com<INetFwRule> rule;
                if (v.vt == VT_DISPATCH && v.pdispVal)
                    (void)v.pdispVal->QueryInterface(__uuidof(INetFwRule), reinterpret_cast<void **>(&rule.p));
                VariantClear(&v);
                VARIANT_BOOL on = VARIANT_FALSE;
                NET_FW_RULE_DIRECTION way = NET_FW_RULE_DIR_OUT;
                NET_FW_ACTION action = NET_FW_ACTION_BLOCK;
                long protocol = 0, profiles = 0;
                if (!rule.p || FAILED(rule->get_Enabled(&on)) || on == VARIANT_FALSE || FAILED(rule->get_Direction(&way)) || way != NET_FW_RULE_DIR_IN ||
                    FAILED(rule->get_Protocol(&protocol)) || (protocol != 17 && protocol != 256) || FAILED(rule->get_Action(&action)) || FAILED(rule->get_Profiles(&profiles)))
                    continue;
                Text program, ports;
                (void)rule->get_ApplicationName(&program.s), (void)rule->get_LocalPorts(&ports.s);
                wchar_t full[1024]; // "%ProgramFiles%\..."
                const DWORD n = program.s ? ExpandEnvironmentStringsW(program.s, full, 1024) : 0;
                rules.push_back({action == NET_FW_ACTION_ALLOW, n && n <= 1024 ? utf8Of(full) : utf8Of(program.s), static_cast<int>(protocol), utf8Of(ports.s), static_cast<int>(profiles & 7)});
            }
            return true;
        }
    }
    Firewall readFirewall(const std::string &program, int port)
    {
        std::string path = program;
        if (path.empty())
        {
            wchar_t own[1024];
            const DWORD n = GetModuleFileNameW(nullptr, own, 1024);
            if (!n || n >= 1024)
                return Firewall::Unknown;
            path = utf8Of(own);
        }
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::vector<FirewallRule> rules;
        std::vector<FirewallProfile> now;
        const bool read = readRules(rules, now);
        if (SUCCEEDED(com))
            CoUninitialize();
        return read ? judgeFirewall(rules, now, path, port) : Firewall::Unknown;
    }
    bool openFirewallPage()
    {
        // learn.microsoft.com "Canonical Names of Control Panel Items"
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", L"control.exe", L"/name Microsoft.WindowsFirewall /page pageConfigureApps", nullptr, SW_SHOWNORMAL)) > 32;
    }
    Firewall firewallNow(const std::string &program, int port)
    {
        struct Last
        {
            std::atomic<Firewall> answer{Firewall::Unknown};
            std::atomic<bool> busy{false};
            std::atomic<int64_t> at{0};
        };
        static Last &last = *new Last; // a thread may still run at the end of the program
        static std::string of;         // only one thread asks: the one that draws
        const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (!last.busy && (of != program || !last.at || now - last.at > 4000))
        {
            if (of != program)
                of = program, last.answer = Firewall::Unknown;
            last.busy = true, last.at = now;
            std::thread([program, port] { last.answer = readFirewall(program, port), last.busy = false; }).detach();
        }
        return last.answer;
    }
#else
    Firewall readFirewall(const std::string &, int) { return Firewall::Unknown; }
    Firewall firewallNow(const std::string &, int) { return Firewall::Unknown; }
    bool openFirewallPage() { return false; }
#endif
}
