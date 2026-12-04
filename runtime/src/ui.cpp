#include "ui.h"
#include "gpu/vk.h"
#include "log.h"

#include <SDL3/SDL.h>

#ifdef __ANDROID__
#include <jni.h>
#include <SDL3/SDL_system.h>

// com.bo3recomp.Dialogs.choice(title, text, buttons[]) -> index (the game's own look, not the system's box)
static int AndroidChoice(const std::string& title, const std::string& text, const std::vector<std::string>& buttons)
{
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    if (!env) return -2;
    jclass cls = env->FindClass("com/bo3recomp/Dialogs");
    if (!cls) { env->ExceptionClear(); return -2; }
    jmethodID mid = env->GetStaticMethodID(cls, "choice", "(Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;)I");
    if (!mid) { env->ExceptionClear(); env->DeleteLocalRef(cls); return -2; }
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray(jsize(buttons.size()), strCls, nullptr);
    for (size_t i = 0; i < buttons.size(); i++)
    {
        jstring b = env->NewStringUTF(buttons[i].c_str());
        env->SetObjectArrayElement(arr, jsize(i), b);
        env->DeleteLocalRef(b);
    }
    jstring jt = env->NewStringUTF(title.c_str()), jx = env->NewStringUTF(text.c_str());
    int r = env->CallStaticIntMethod(cls, mid, jt, jx, arr);
    if (env->ExceptionCheck()) { env->ExceptionClear(); r = -2; }
    env->DeleteLocalRef(jt); env->DeleteLocalRef(jx); env->DeleteLocalRef(arr); env->DeleteLocalRef(cls);
    return r;
}
#endif

int UiChoice(const std::string& title, const std::string& text, const std::vector<std::string>& buttons)
{
#ifdef __ANDROID__
    { int r = AndroidChoice(title, text, buttons); if (r != -2) return r; }   // (-2: no Java side, system box below)
#endif
    std::vector<SDL_MessageBoxButtonData> bd;
    for (size_t i = 0; i < buttons.size(); i++) bd.push_back({ 0, int(i), buttons[i].c_str() });
    SDL_MessageBoxData md{};
    md.flags = SDL_MESSAGEBOX_INFORMATION | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
    md.window = g_vk.window;
    md.title = title.c_str();
    md.message = text.c_str();
    md.numbuttons = int(bd.size());
    md.buttons = bd.data();
    int id = -1;
    if (!SDL_ShowMessageBox(&md, &id)) { LogWarn("ui: message box failed: %s", SDL_GetError()); return -1; }
    return id;
}

void UiMessage(const std::string& title, const std::string& text) { UiChoice(title, text, { "OK" }); }

#ifdef __ANDROID__
#include <jni.h>
#include <SDL3/SDL_system.h>

// com.bo3recomp.Dialogs.form(title, text, labels[], secret[]) -> String[] values, or null if cancelled
bool UiForm(const std::string& title, const std::string& text, std::vector<UiField>& fields)
{
    JNIEnv* env = (JNIEnv*)SDL_GetAndroidJNIEnv();
    if (!env) return false;
    jclass cls = env->FindClass("com/bo3recomp/Dialogs");
    if (!cls) { env->ExceptionClear(); LogWarn("ui: no Dialogs class"); return false; }
    jmethodID mid = env->GetStaticMethodID(cls, "form", "(Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;[Z)[Ljava/lang/String;");
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray labels = env->NewObjectArray(jsize(fields.size()), strCls, nullptr);
    jbooleanArray secret = env->NewBooleanArray(jsize(fields.size()));
    for (size_t i = 0; i < fields.size(); i++)
    {
        jstring l = env->NewStringUTF(fields[i].label.c_str());
        env->SetObjectArrayElement(labels, jsize(i), l);
        env->DeleteLocalRef(l);
        jboolean b = fields[i].secret;
        env->SetBooleanArrayRegion(secret, jsize(i), 1, &b);
    }
    jstring jt = env->NewStringUTF(title.c_str()), jx = env->NewStringUTF(text.c_str());
    jobjectArray r = (jobjectArray)env->CallStaticObjectMethod(cls, mid, jt, jx, labels, secret);
    bool ok = false;
    if (env->ExceptionCheck()) env->ExceptionClear();
    else if (r)
    {
        for (size_t i = 0; i < fields.size() && i < size_t(env->GetArrayLength(r)); i++)
        {
            jstring v = (jstring)env->GetObjectArrayElement(r, jsize(i));
            const char* c = v ? env->GetStringUTFChars(v, nullptr) : nullptr;
            fields[i].value = c ? c : "";
            if (c) env->ReleaseStringUTFChars(v, c);
            if (v) env->DeleteLocalRef(v);
        }
        ok = true;
        env->DeleteLocalRef(r);
    }
    env->DeleteLocalRef(jt); env->DeleteLocalRef(jx); env->DeleteLocalRef(labels); env->DeleteLocalRef(secret); env->DeleteLocalRef(cls);
    return ok;
}

#elif defined(BO3_IOS)
// (UiForm: a UIAlertController with text fields, ios_support.mm)
#elif defined(_WIN32)
// A native Win32 window with a text, one edit box per field (password style for secret ones) and OK / Cancel; runs its own
// message loop on the calling thread.
#include <windows.h>
namespace
{
struct FormState
{
    std::vector<UiField>* fields = nullptr;
    std::vector<HWND> edits;
    bool ok = false, done = false;
};

std::wstring Wide(const std::string& s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(size_t(std::max(n, 1)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    w.resize(size_t(std::max(n - 1, 0)));
    return w;
}

std::string Narrow(const std::wstring& w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(size_t(std::max(n, 1)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
    s.resize(size_t(std::max(n - 1, 0)));
    return s;
}

LRESULT CALLBACK FormProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    FormState* st = reinterpret_cast<FormState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (m)
    {
    case WM_CREATE:
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
        return 0;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK && st)
        {
            for (size_t i = 0; i < st->edits.size() && i < st->fields->size(); i++)
            {
                wchar_t buf[512];
                GetWindowTextW(st->edits[i], buf, 512);
                (*st->fields)[i].value = Narrow(buf);
            }
            st->ok = true;
            DestroyWindow(h);
        }
        else if (LOWORD(w) == IDCANCEL) DestroyWindow(h);
        return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: if (st) st->done = true; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
}

bool UiForm(const std::string& title, const std::string& text, std::vector<UiField>& fields)
{
    static const bool registered = [] {
        WNDCLASSW wc{};
        wc.lpfnWndProc = FormProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"Bo3RecompForm";
        return RegisterClassW(&wc) != 0;
    }();
    if (!registered) return false;
    FormState st;
    st.fields = &fields;
    const int W = 420, pad = 14;
    int lines = 1, col = 0;
    for (char c : text) { if (c == '\n' || ++col > 58) { lines++; col = 0; } }
    const int textH = 18 * lines;
    const int H = pad + textH + 12 + int(fields.size()) * 50 + 40 + pad;
    RECT r{ 0, 0, W, H };
    const DWORD style = WS_CAPTION | WS_SYSMENU | WS_POPUP, ex = WS_EX_TOPMOST | WS_EX_CONTROLPARENT | WS_EX_DLGMODALFRAME;
    AdjustWindowRectEx(&r, style, FALSE, ex);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    HWND h = CreateWindowExW(ex, L"Bo3RecompForm", Wide(title).c_str(), style, (GetSystemMetrics(SM_CXSCREEN) - ww) / 2, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2,
                             ww, wh, nullptr, nullptr, GetModuleHandleW(nullptr), &st);
    if (!h) return false;
    HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    auto child = [&](const wchar_t* cls, const std::wstring& txt, DWORD sty, int x, int y, int cw, int ch, int id) {
        HWND c = CreateWindowExW(0, cls, txt.c_str(), WS_CHILD | WS_VISIBLE | sty, x, y, cw, ch, h, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return c;
    };
    int y = pad;
    child(L"STATIC", Wide(text), SS_LEFT, pad, y, W - 2 * pad, textH, 0);
    y += textH + 12;
    for (size_t i = 0; i < fields.size(); i++)
    {
        child(L"STATIC", Wide(fields[i].label), SS_LEFT, pad, y, W - 2 * pad, 16, 0);
        HWND e = child(L"EDIT", Wide(fields[i].value), WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | (fields[i].secret ? ES_PASSWORD : 0), pad, y + 18, W - 2 * pad, 24, 100 + int(i));
        st.edits.push_back(e);
        y += 50;
    }
    child(L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, W - 2 * 90 - pad - 8, y + 4, 90, 28, IDOK);
    child(L"BUTTON", L"Cancelar", BS_PUSHBUTTON | WS_TABSTOP, W - 90 - pad, y + 4, 90, 28, IDCANCEL);
    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
    if (!st.edits.empty()) SetFocus(st.edits[0]);
    MSG msg;
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0)
        if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return st.ok;
}
#else
#include <cstdio>
#include <sys/wait.h>

namespace
{
std::string Quote(const std::string& s)
{
    std::string o = "'";
    for (char c : s) { if (c == '\'') o += "'\\''"; else o += c; }
    return o + "'";
}
}

// zenity --forms: the values come back on one line, separated by the separator
bool UiForm(const std::string& title, const std::string& text, std::vector<UiField>& fields)
{
    const std::string sep = "\x1f";
    std::string cmd = "zenity --forms --width=420 --title=" + Quote(title) + " --text=" + Quote(text) + " --separator=" + Quote(sep);
    for (auto& f : fields) cmd += (f.secret ? " --add-password=" : " --add-entry=") + Quote(f.label);
    cmd += " 2>/dev/null";
    FILE* p = popen(cmd.c_str(), "r");
    if (!p) return false;
    std::string out;
    char buf[512];
    while (fgets(buf, sizeof(buf), p)) out += buf;
    int rc = pclose(p);
    if (rc != 0) return false;   // cancelled (or no zenity)
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    size_t pos = 0;
    for (auto& f : fields)
    {
        size_t e = out.find(sep, pos);
        f.value = out.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
        pos = e == std::string::npos ? out.size() : e + sep.size();
    }
    return true;
}
#endif
