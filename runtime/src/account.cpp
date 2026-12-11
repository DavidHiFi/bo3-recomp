#include "account.h"
#include "http.h"
#include "json_mini.h"
#include "log.h"
#include "ui.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <unistd.h>
#include <cstdlib>
#include <mutex>

using namespace json_mini;

namespace
{
const char* kFile = "account.txt";
std::recursive_mutex s_lock;
std::string s_url, s_key, s_username, s_refresh, s_token;
std::chrono::steady_clock::time_point s_tokenTime;
bool s_skip = false;

void Load()
{
    FILE* f = fopen(kFile, "r");
    if (!f) return;
    char line[2048];
    while (fgets(line, sizeof(line), f))
    {
        std::string l = line;
        while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
        if (!l.compare(0, 9, "username=")) s_username = l.substr(9);
        else if (!l.compare(0, 8, "refresh=")) s_refresh = l.substr(8);
        else if (l == "skip=1") s_skip = true;
    }
    fclose(f);
}

void Save()
{
    FILE* f = fopen(kFile, "w");
    if (!f) { LogWarn("account: can't write %s", kFile); return; }
    fprintf(f, "# BO3 Recomp online account (delete this file to sign out / be asked again)\n");
    if (s_skip) fprintf(f, "skip=1\n");
    else fprintf(f, "username=%s\nrefresh=%s\n", s_username.c_str(), s_refresh.c_str());
    fclose(f);
}

std::vector<std::pair<std::string, std::string>> H(const std::string& bearer = "")
{
    std::vector<std::pair<std::string, std::string>> h = { { "apikey", s_key }, { "Content-Type", "application/json" } };
    if (!bearer.empty()) h.push_back({ "Authorization", "Bearer " + bearer });
    return h;
}

bool TakeSession(const HttpResponse& r)
{
    std::string t = JsonField(r.body, "access_token"), rf = JsonField(r.body, "refresh_token");
    if (r.status != 200 || t.empty()) return false;
    s_token = t;
    s_refresh = rf;
    s_tokenTime = std::chrono::steady_clock::now();
    return true;
}

// Supabase error text of a reply (for the dialogs)
std::string ErrorText(const HttpResponse& r)
{
    if (!r.status) return "No connection: " + r.error;
    for (const char* k : { "msg", "error_description", "message", "error" })
    {
        std::string v = JsonField(r.body, k);
        if (!v.empty()) return v;
    }
    return "Error " + std::to_string(r.status);
}

bool PasswordSignIn(const std::string& email, const std::string& password)
{
    HttpResponse r = HttpRequest("POST", s_url + "/auth/v1/token?grant_type=password", H(),
                                 "{\"email\":\"" + JsonEscape(email) + "\",\"password\":\"" + JsonEscape(password) + "\"}");
    return TakeSession(r);
}

bool ValidName(const std::string& n)
{
    if (n.size() < 3 || n.size() > 15) return false;
    return std::all_of(n.begin(), n.end(), [](char c) { return isalnum((unsigned char)c) || c == '_'; });
}

std::string Trim(std::string s)
{
    while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && isspace((unsigned char)s[i])) i++;
    return s.substr(i);
}

bool CreateAccount()
{
    std::string err;
    for (;;)
    {
        std::vector<UiField> f = { { "Username (3-15: letters, numbers, _)" }, { "Password (at least 6)", true },
                                   { "Repeat password", true }, { "Email (to recover the password)" } };
        if (!UiForm("Sign up - BO3 Online", (err.empty() ? std::string() : err + "\n\n") +
                    "The username is your name in the game and cannot be repeated.", f)) return false;
        std::string name = Trim(f[0].value), pass = f[1].value, email = Trim(f[3].value);
        if (!ValidName(name)) { err = "Invalid name: 3 to 15 characters, letters, numbers and _ only."; continue; }
        if (pass.size() < 6) { err = "The password must be at least 6 characters."; continue; }
        if (pass != f[2].value) { err = "The passwords do not match."; continue; }
        if (email.find('@') == std::string::npos || email.find('.') == std::string::npos) { err = "Invalid email."; continue; }
        HttpResponse av = HttpRequest("POST", s_url + "/rest/v1/rpc/username_available", H(), "{\"p_username\":\"" + JsonEscape(name) + "\"}");
        if (av.status != 200) { err = ErrorText(av); continue; }
        if (av.body.find("true") == std::string::npos) { err = "The name \"" + name + "\" already taken."; continue; }
        HttpResponse su = HttpRequest("POST", s_url + "/auth/v1/signup", H(),
                                      "{\"email\":\"" + JsonEscape(email) + "\",\"password\":\"" + JsonEscape(pass) + "\",\"data\":{\"username\":\"" + JsonEscape(name) + "\"}}");
        if (!TakeSession(su))
        {
            err = su.status == 200 ? std::string("The account must confirm the email (turn off \"Confirm email\" in Supabase).") : ErrorText(su);
            if (err.find("already") != std::string::npos) err = "That email has an account: use \"I already have one\".";
            continue;
        }
        HttpResponse pr = HttpRequest("POST", s_url + "/rest/v1/profiles", H(s_token), "{\"username\":\"" + JsonEscape(name) + "\"}");
        if (pr.status < 200 || pr.status >= 300)
        {
            err = pr.status == 409 ? "The name \"" + name + "\" already taken." : ErrorText(pr);
            s_token.clear();
            continue;
        }
        s_username = name;
        Log("account: created \"%s\"", name.c_str());
        UiMessage("BO3 Online", "Account created. Welcome, " + name + "!");
        return true;
    }
}

bool SignIn()
{
    std::string err;
    for (;;)
    {
        std::vector<UiField> f = { { "Username" }, { "Password", true } };
        if (!UiForm("Sign in - BO3 Online", err.empty() ? "Your username and password." : err, f)) return false;
        std::string name = Trim(f[0].value);
        HttpResponse r = HttpRequest("POST", s_url + "/rest/v1/rpc/resolve_login", H(),
                                     "{\"p_username\":\"" + JsonEscape(name) + "\",\"p_password\":\"" + JsonEscape(f[1].value) + "\"}");
        if (r.status != 200) { err = ErrorText(r); continue; }
        std::string email = r.body;
        email.erase(std::remove(email.begin(), email.end(), '"'), email.end());
        email = Trim(email);
        if (email.empty() || email == "null") { err = "Usuario o contraseña incorrectos."; continue; }
        if (!PasswordSignIn(email, f[1].value)) { err = "No se pudo iniciar sesión, probá de nuevo."; continue; }
        // the exact spelling of the name comes from the profile
        HttpResponse pr = HttpRequest("GET", s_url + "/rest/v1/profiles?select=username", H(s_token), "");
        std::string n = JsonField(pr.body, "username");
        s_username = n.empty() ? name : n;
        Log("account: signed in as \"%s\"", s_username.c_str());
        return true;
    }
}

// The link of Supabase's default "Reset Password" email, copied (not opened: opening it uses it up):
// .../auth/v1/verify?token=<hash>&type=recovery&redirect_to=... -> the hash ("" = not a link).
std::string RecoveryLinkToken(const std::string& text)
{
    size_t p = text.find("token=");
    while (p != std::string::npos && p > 0 && text[p - 1] != '?' && text[p - 1] != '&') p = text.find("token=", p + 1);
    if (p == std::string::npos) return "";
    std::string out;
    for (size_t i = p + 6; i < text.size() && text[i] != '&' && text[i] != '#' && !isspace((unsigned char)text[i]); i++)
    {
        if (text[i] == '%' && i + 2 < text.size() && isxdigit((unsigned char)text[i + 1]) && isxdigit((unsigned char)text[i + 2]))
        {
            out += char(std::stoi(text.substr(i + 1, 2), nullptr, 16));
            i += 2;
        }
        else out += text[i];
    }
    return out;
}

// Recovery: Supabase mails a code (a "Reset Password" template with {{ .Token }}, editable with a custom
// SMTP) or, with the default template, a link that the player copies here. Either signs the user in so
// the new password can be set here.
bool Recover()
{
    std::vector<UiField> f = { { "Account email" } };
    if (!UiForm("Recover password", "We will send you a code or a link by email.", f)) return false;
    std::string email = Trim(f[0].value);
    HttpResponse r = HttpRequest("POST", s_url + "/auth/v1/recover", H(), "{\"email\":\"" + JsonEscape(email) + "\"}");
    if (r.status != 200) { UiMessage("Recover password", "Could not send the email: " + ErrorText(r)); return false; }
    std::string err;
    for (;;)
    {
        std::vector<UiField> g = { { "Code or link from email" }, { "New password (at least 6)", true }, { "Repeat password", true } };
        if (!UiForm("Recover password", (err.empty() ? std::string() : err + "\n\n") +
                    "Check your email (also the spam folder). If you got a link, do not open it: copy it (hold it or right-click > Copy link) and paste it here.", g)) return false;
        if (g[1].value.size() < 6) { err = "The password must be at least 6 characters."; continue; }
        if (g[1].value != g[2].value) { err = "The passwords do not match."; continue; }
        const std::string link = RecoveryLinkToken(g[0].value);
        HttpResponse v = HttpRequest("POST", s_url + "/auth/v1/verify", H(), link.empty()
            ? "{\"type\":\"recovery\",\"email\":\"" + JsonEscape(email) + "\",\"token\":\"" + JsonEscape(Trim(g[0].value)) + "\"}"
            : "{\"type\":\"recovery\",\"token_hash\":\"" + JsonEscape(link) + "\"}");
        if (!TakeSession(v))
        {
            LogWarn("account: recovery verify failed (%d, %s) %s", v.status, link.empty() ? "code" : "link", ErrorText(v).c_str());
            err = link.empty() ? "Wrong or expired code." : "Link used or expired (opening uses it). Request another email, copy the link without opening.";
            continue;
        }
        HttpResponse u = HttpRequest("PUT", s_url + "/auth/v1/user", H(s_token), "{\"password\":\"" + JsonEscape(g[1].value) + "\"}");
        if (u.status != 200) { err = ErrorText(u); continue; }
        HttpResponse pr = HttpRequest("GET", s_url + "/rest/v1/profiles?select=username", H(s_token), "");
        s_username = JsonField(pr.body, "username");
        UiMessage("Recover password", "Done, password changed." + (s_username.empty() ? std::string() : " User: " + s_username));
        return true;
    }
}

bool Refresh()
{
    if (s_refresh.empty()) return false;
    HttpResponse r = HttpRequest("POST", s_url + "/auth/v1/token?grant_type=refresh_token", H(), "{\"refresh_token\":\"" + JsonEscape(s_refresh) + "\"}");
    if (!TakeSession(r)) { LogWarn("account: session refresh failed (%d) %s", r.status, ErrorText(r).c_str()); return false; }
    Save();   // refresh tokens rotate
    return true;
}
}

bool AccountInit(const std::string& url, const std::string& key)
{
    std::lock_guard g(s_lock);
    s_url = url;
    s_key = key;
    Load();
    // every launch: a way to switch (or sign in after "Ahora no")
    bool known = s_skip || !s_refresh.empty();
    // (the launcher app handles the account: its from_launcher file in the data folder skips this prompt)
    if (known && !getenv("BO3_NO_ACCOUNT_PROMPT") && access("from_launcher", F_OK) != 0)
    {
        std::string who = s_skip ? "No online account." : "Cuenta: " + s_username;
        int c = UiChoice("BO3 Online", who, { s_skip ? "Continue as guest" : "Continue", s_skip ? "Sign in" : "Switch account" });
        if (c == 1)
        {
            s_skip = false;
            s_username.clear();
            s_refresh.clear();
            s_token.clear();
            Save();
        }
    }
    if (s_skip) return false;
    if (!s_refresh.empty() && Refresh()) { Log("account: \"%s\" signed in", s_username.c_str()); return true; }
    for (;;)
    {
        int c = UiChoice("BO3 Online",
                         "You need an account for online play and cloud saves of your progress.\n\nThe username is your name in the game.",
                         { "Sign up", "I already have an account", "Forgot my password", "Not now" });
        bool ok = c == 0 ? CreateAccount() : c == 1 ? SignIn() : c == 2 ? Recover() : false;
        if (ok) { s_skip = false; Save(); return true; }
        if (c == 3) { s_skip = true; Save(); Log("account: skipped (delete account.txt to be asked again)"); return false; }
        if (c < 0) { Log("account: dialog closed - no account this time"); return false; }   // back: ask again next launch
    }
}

std::string AccountToken()
{
    std::lock_guard g(s_lock);
    if (s_token.empty() && s_refresh.empty()) return {};
    if (s_token.empty() || std::chrono::steady_clock::now() - s_tokenTime > std::chrono::minutes(50)) Refresh();
    return s_token;
}

std::string AccountUsername()
{
    std::lock_guard g(s_lock);
    return s_username;
}

bool AccountLauncherAction(int action, const std::string& url, const std::string& key)
{
    std::lock_guard g(s_lock);
    s_url = url;
    s_key = key;
    s_username.clear(); s_refresh.clear(); s_token.clear(); s_skip = false;
    Load();
    bool ok = false;
    if (action == 0) { s_skip = false; ok = SignIn(); }
    else if (action == 1) { s_skip = false; ok = CreateAccount(); }
    else if (action == 2) { remove(kFile); return true; }
    else if (action == 3) { s_skip = true; ok = true; }
    if (ok) Save();
    return ok;
}
