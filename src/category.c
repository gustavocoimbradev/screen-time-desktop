/* What kind of use is the foreground app?  Work/study tools, games, entertainment
 * or other. Browsers are classified by the page title (tab) when it is known.
 * The user profile (what the PC is used for) lives in HKCU\Software\ScreenTimeDesktop. */
#include "common.h"
#include <wchar.h>

#define REG_KEY L"Software\\ScreenTimeDesktop"

static const wchar_t *GAME_PATHS[] = {
    L"\\steamapps\\common\\", L"\\epic games\\", L"\\riot games\\", L"\\xboxgames\\", L"\\gog galaxy\\games\\",
    L"\\ea games\\", L"\\ubisoft game launcher\\games\\", L"\\battle.net\\", L"\\rockstar games\\",
    L"\\windowsapps\\microsoft.minecraft", L"\\roblox\\", L"\\gamecenter\\", NULL };
static const wchar_t *GAME_EXES[] = {
    L"steam.exe", L"steamwebhelper.exe", L"epicgameslauncher.exe", L"riotclientservices.exe", L"riotclientux.exe",
    L"riot client.exe", L"leagueclient.exe", L"leagueclientux.exe", L"league of legends.exe", L"valorant.exe", L"valorant-win64-shipping.exe",
    L"robloxplayerbeta.exe", L"battle.net.exe", L"eadesktop.exe", L"origin.exe", L"upc.exe", L"galaxyclient.exe",
    L"minecraft.exe", L"minecraftlauncher.exe", L"xboxpcapp.exe", L"gamebar.exe", L"playnite.desktopapp.exe",
    L"rockstarlauncher.exe", L"heroic.exe", NULL };
static const wchar_t *FUN_EXES[] = {
    L"spotify.exe", L"vlc.exe", L"mpc-hc64.exe", L"mpc-hc.exe", L"mpc-be64.exe", L"potplayermini64.exe",
    L"potplayer.exe", L"wmplayer.exe", L"video.ui.exe", L"netflix.exe", L"primevideo.exe", L"disneyplus.exe",
    L"discord.exe", L"tiktok.exe", L"instagram.exe", L"twitch.exe", L"stremio.exe", L"plex.exe", L"kodi.exe",
    L"mpv.exe", L"deezer.exe", L"applemusic.exe", L"amazonmusic.exe", NULL };
static const wchar_t *WORK_EXES[] = {
    L"code.exe", L"code - insiders.exe", L"cursor.exe", L"windsurf.exe", L"devenv.exe", L"idea64.exe", L"pycharm64.exe",
    L"webstorm64.exe", L"rider64.exe", L"clion64.exe", L"goland64.exe", L"phpstorm64.exe", L"datagrip64.exe",
    L"rustrover64.exe", L"studio64.exe", L"sublime_text.exe", L"notepad++.exe", L"zed.exe", L"windowsterminal.exe",
    L"wt.exe", L"cmd.exe", L"powershell.exe", L"pwsh.exe", L"wsl.exe", L"wslhost.exe", L"mintty.exe", L"alacritty.exe",
    L"wezterm-gui.exe", L"excel.exe", L"winword.exe", L"powerpnt.exe", L"onenote.exe", L"outlook.exe", L"olk.exe",
    L"msaccess.exe", L"mspub.exe", L"visio.exe", L"teams.exe", L"ms-teams.exe", L"slack.exe", L"zoom.exe",
    L"webex.exe", L"figma.exe", L"photoshop.exe", L"illustrator.exe", L"indesign.exe", L"afterfx.exe",
    L"adobe premiere pro.exe", L"lightroom.exe", L"blender.exe", L"notion.exe", L"obsidian.exe", L"acrobat.exe",
    L"acrord32.exe", L"postman.exe", L"insomnia.exe", L"dbeaver.exe", L"ssms.exe", L"azuredatastudio.exe",
    L"unity.exe", L"unrealeditor.exe", L"docker desktop.exe", L"gitkraken.exe", L"githubdesktop.exe",
    L"sourcetree.exe", L"fork.exe", L"claude.exe", L"chatgpt.exe", L"anki.exe", L"zotero.exe", L"mendeley.exe",
    L"libreoffice.exe", L"soffice.bin", L"swriter.exe", L"scalc.exe", L"wps.exe", L"et.exe", L"wpp.exe",
    L"autocad.exe", L"acad.exe", L"revit.exe", L"sketchup.exe", L"solidworks.exe", L"matlab.exe", L"rstudio.exe",
    L"spyder.exe", L"jupyter-lab.exe", L"anydesk.exe", L"mstsc.exe", L"vmware.exe", L"virtualbox.exe",
    L"clickup.exe", L"linear.exe", L"todoist.exe", L"trello.exe", L"miro.exe", L"canva.exe", L"davinci resolve.exe",
    L"resolve.exe", L"obs64.exe", NULL };
static const wchar_t *BROWSERS[] = {
    L"chrome.exe", L"msedge.exe", L"firefox.exe", L"brave.exe", L"opera.exe", L"vivaldi.exe", L"arc.exe",
    L"zen.exe", L"librewolf.exe", L"waterfox.exe", L"iexplore.exe", L"thorium.exe", L"floorp.exe", NULL };
static const wchar_t *FUN_TITLES[] = {
    L"youtube", L"netflix", L"twitch", L"prime video", L"disney+", L"globoplay", L"crunchyroll", L"tiktok",
    L"instagram", L"facebook", L"reddit", L"/ x", L"twitter", L"kick.com", L"9gag", L"pinterest", L"spotify",
    L"hbo max", L" | max", L"star+", L"paramount+", L"pluto tv", L"deezer", L"soundcloud", L"twitch.tv",
    L"steam", L"epic games", L"roblox", L"poki", L"friv", L"chess.com", L"lichess", L"letterboxd", L"9anime",
    L"whatsapp", L"telegram", L"messenger", NULL };
static const wchar_t *WORK_TITLES[] = {
    L"github", L"gitlab", L"bitbucket", L"stack overflow", L"stackoverflow", L"google docs", L"documentos google",
    L"planilhas google", L"google sheets", L"apresentações google", L"google slides", L"google drive", L"notion",
    L"jira", L"confluence", L"figma", L"trello", L"linear", L"gmail", L"outlook", L"chatgpt", L"claude",
    L"localhost", L"127.0.0.1", L"vercel", L"aws console", L"amazon web services", L"azure", L"google cloud", L"firebase", L"supabase",
    L"coursera", L"udemy", L"alura", L"khan academy", L"wikipedia", L"moodle", L"classroom", L"canvas",
    L"duolingo", L"mdn", L"developer.mozilla", L"learn.microsoft", L"docs.", L"documentation", L"documentação",
    L"meet.google", L"google meet", L"zoom", L"teams", L"slack", L"miro", L"canva", L"overleaf", L"leetcode",
    L"hackerrank", L"codepen", L"codesandbox", L"replit", L"npm", L"pypi", L"docker hub", L"clickup", L"asana",
    L"monday.com", L"hubspot", L"salesforce", L"linkedin", L"calendar", L"agenda", L"drive.google", NULL };

static int in_list(const wchar_t *s, const wchar_t **list) {
    for (int i = 0; list[i]; i++) if (!wcscmp(s, list[i])) return 1;
    return 0;
}
static int has_any(const wchar_t *s, const wchar_t **list) {
    for (int i = 0; list[i]; i++) if (wcsstr(s, list[i])) return 1;
    return 0;
}
static void lower(wchar_t *s) { CharLowerW(s); }

/* path: full image path (any case), title: window title or NULL */
int category_of(const wchar_t *path, const wchar_t *title) {
    if (!path || !path[0]) return CAT_OTHER;
    wchar_t p[MAX_PATH * 2];
    wcsncpy(p, path, MAX_PATH * 2 - 1); p[MAX_PATH * 2 - 1] = 0;
    lower(p);
    const wchar_t *exe = wcsrchr(p, L'\\'); exe = exe ? exe + 1 : p;
    if (has_any(p, GAME_PATHS) || in_list(exe, GAME_EXES)) return CAT_GAMES;
    if (in_list(exe, BROWSERS)) {
        if (!title || !title[0]) return CAT_OTHER;
        wchar_t t[512]; wcsncpy(t, title, 511); t[511] = 0; lower(t);
        if (has_any(t, FUN_TITLES)) return CAT_FUN;
        if (has_any(t, WORK_TITLES)) return CAT_WORK;
        return CAT_OTHER;
    }
    if (in_list(exe, FUN_EXES)) return CAT_FUN;
    if (in_list(exe, WORK_EXES)) return CAT_WORK;
    if (title && !wcscmp(exe, L"javaw.exe")) {           /* Minecraft Java */
        wchar_t t[256]; wcsncpy(t, title, 255); t[255] = 0; lower(t);
        if (wcsstr(t, L"minecraft")) return CAT_GAMES;
    }
    return CAT_OTHER;
}

/* Category of the foreground window right now (cached per window + title). */
int category_foreground(void) {
    static HWND lastWnd; static DWORD lastPid; static wchar_t lastPath[MAX_PATH * 2]; static int lastCat = CAT_OTHER;
    HWND w = GetForegroundWindow();
    if (!w) return CAT_OTHER;
    DWORD pid = 0; GetWindowThreadProcessId(w, &pid);
    wchar_t title[512]; title[0] = 0;
    GetWindowTextW(w, title, 512);
    if (w != lastWnd || pid != lastPid) {
        lastWnd = w; lastPid = pid; lastPath[0] = 0;
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (h) {
            DWORD n = MAX_PATH * 2;
            if (!QueryFullProcessImageNameW(h, 0, lastPath, &n)) lastPath[0] = 0;
            CloseHandle(h);
        }
    }
    lastCat = category_of(lastPath, title);
    return lastCat;
}

/* ---------------- profile ---------------- */
static int s_profile = -1;
int profile_get(void) {
    if (s_profile < 0) {
        DWORD v = 0, sz = sizeof(v);
        s_profile = RegGetValueW(HKEY_CURRENT_USER, REG_KEY, L"Profile", RRF_RT_REG_DWORD, NULL, &v, &sz) == ERROR_SUCCESS ? (int)v : 0;
    }
    return s_profile;
}
void profile_set(int p) {
    HKEY k;
    s_profile = p;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) == ERROR_SUCCESS) {
        DWORD v = (DWORD)p;
        RegSetValueExW(k, L"Profile", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
        RegCloseKey(k);
    }
}
/* Work/study is unavoidable: when the profile includes it, only leisure is judged. */
int profile_judges_leisure(void) { return (profile_get() & (PROF_WORK | PROF_STUDY)) != 0; }

const wchar_t *category_name(int cat) {
    int p = profile_get();
    switch (cat) {
    case CAT_WORK:
        if ((p & PROF_WORK) && (p & PROF_STUDY)) return L"Trabalho e estudo";
        if (p & PROF_STUDY) return L"Estudo";
        if (p & PROF_WORK) return L"Trabalho";
        return L"Produtividade";
    case CAT_GAMES: return L"Jogos";
    case CAT_FUN:   return L"Entretenimento";
    default:        return L"Outros";
    }
}
