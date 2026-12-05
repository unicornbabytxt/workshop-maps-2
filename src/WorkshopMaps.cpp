#include "WorkshopMaps.h"
#include "Thumbs.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <oleauto.h>
#include <natupnp.h>

#include <thread>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwctype>
#include <fstream>

#include "bakkesmod/wrappers/http/HttpWrapper.h"
#include "bakkesmod/wrappers/includes.h"
#include "imgui/imgui.h"
#include "imgui/imgui_stdlib.h"

namespace fs = std::filesystem;

BAKKESMOD_PLUGIN(WorkshopMaps, "Workshop Maps 2.0", "1.14.1", PLUGINTYPE_FREEPLAY)

namespace
{
	const char* kSite = "https://bakkesplugins.com/maps";
	const char* kInstallingSuffix = ".installing";   // a map folder that's still being unpacked, skipped by the map list
	const char* kCdn = "https://cdn.bakkesplugins.com/";
	const int kPort = 7777;
	const unsigned short kFindPort = 47778;   // hosts answer "who's hosting?" questions from the local network on this port
	const int kTexturesMapId = 96;   // the workshop textures pack is posted on bakkesplugins as "map" 96
	const char* kTexturesUrl = "https://videogamemods.com/vgm/rocketleague/mods/workshop-textures";
	const char* kRadminUrl = "https://www.radmin-vpn.com/";
	// The shared files most workshop maps need. Without them maps show up black or pink.
	const char* kTextureFiles[] = {
		"EditorLandscapeResources.upk", "EditorMaterials.upk", "EditorMeshes.upk", "EditorResources.upk",
		"Engine_MI_Shaders.upk", "EngineBuildings.upk", "EngineDebugMaterials.upk", "EngineMaterials.upk",
		"EngineResources.upk", "EngineVolumetrics.upk", "MapTemplateIndex.upk", "MapTemplates.upk",
		"mods.upk", "NodeBuddies.upk" };
	const char* kIssuesUrl = "https://github.com/unicornbabytxt/workshop-maps-2/issues";
	const char* kPluginDownloadUrl = "https://github.com/unicornbabytxt/workshop-maps-2/releases/latest/download/WorkshopMaps2.dll";
	const char* kSupportUrl = "https://buymeacoffee.com/unicornbaby.txt";
#ifndef WM_BUILD
#define WM_BUILD 0
#endif
	// Built files are published to the "dist" branch of the repo by GitHub Actions.
	// The Browse tab's map list. It lives in the repo so it can be refreshed without shipping a new build.
	// Room servers for Play with Friends. Also in the repo, so a server can be added or moved without a new build.
	const char* kRelaysUrl = "https://raw.githubusercontent.com/unicornbabytxt/workshop-maps-2/main/data/relays.tsv";
	const char* kCatalogUrl = "https://raw.githubusercontent.com/unicornbabytxt/workshop-maps-2/main/data/maps.tsv";
	// Same version file as below, read through GitHub's API. No cache in front of it, so it's right the second a build lands.
	const char* kUpdateApiUrl = "https://api.github.com/repos/unicornbabytxt/workshop-maps-2/contents/version.txt?ref=dist";
	const char* kUpdateBase = "https://raw.githubusercontent.com/unicornbabytxt/workshop-maps-2/dist/";

	// ---- Look and feel, applied only to this plugin's window ----
	const ImVec4 kAccent(0.20f, 0.62f, 0.98f, 1.f);
	const ImVec4 kAccentHover(0.32f, 0.70f, 1.00f, 1.f);
	const ImVec4 kAccentDown(0.14f, 0.52f, 0.88f, 1.f);
	const ImVec4 kGood(0.45f, 0.88f, 0.58f, 1.f);
	const ImVec4 kBad(1.00f, 0.47f, 0.42f, 1.f);
	const ImVec4 kWarn(1.00f, 0.78f, 0.32f, 1.f);
	int gThemeColors = 0, gThemeVars = 0;

	void PushTheme()
	{
		auto color = [](ImGuiCol idx, float r, float g, float b, float a = 1.f) { ImGui::PushStyleColor(idx, ImVec4(r, g, b, a)); ++gThemeColors; };
		auto var1 = [](ImGuiStyleVar idx, float v) { ImGui::PushStyleVar(idx, v); ++gThemeVars; };
		auto var2 = [](ImGuiStyleVar idx, float x, float y) { ImGui::PushStyleVar(idx, ImVec2(x, y)); ++gThemeVars; };
		gThemeColors = gThemeVars = 0;

		var1(ImGuiStyleVar_WindowRounding, 10.f);
		var1(ImGuiStyleVar_ChildRounding, 8.f);
		var1(ImGuiStyleVar_FrameRounding, 6.f);
		var1(ImGuiStyleVar_PopupRounding, 8.f);
		var1(ImGuiStyleVar_GrabRounding, 6.f);
		var1(ImGuiStyleVar_TabRounding, 6.f);
		var1(ImGuiStyleVar_ScrollbarRounding, 8.f);
		var1(ImGuiStyleVar_WindowBorderSize, 0.f);
		var1(ImGuiStyleVar_FrameBorderSize, 0.f);
		var2(ImGuiStyleVar_WindowPadding, 18.f, 16.f);
		var2(ImGuiStyleVar_FramePadding, 10.f, 6.f);
		var2(ImGuiStyleVar_ItemSpacing, 10.f, 9.f);

		color(ImGuiCol_WindowBg, 0.07f, 0.08f, 0.10f, 0.98f);
		color(ImGuiCol_ChildBg, 0.10f, 0.11f, 0.14f);
		color(ImGuiCol_PopupBg, 0.10f, 0.11f, 0.14f);
		color(ImGuiCol_Border, 0.20f, 0.22f, 0.27f);
		color(ImGuiCol_Separator, 0.18f, 0.20f, 0.25f);
		color(ImGuiCol_Text, 0.93f, 0.94f, 0.96f);
		color(ImGuiCol_TextDisabled, 0.52f, 0.55f, 0.62f);
		color(ImGuiCol_TitleBg, 0.07f, 0.08f, 0.10f);
		color(ImGuiCol_TitleBgActive, 0.07f, 0.08f, 0.10f);
		color(ImGuiCol_TitleBgCollapsed, 0.07f, 0.08f, 0.10f);
		color(ImGuiCol_FrameBg, 0.14f, 0.16f, 0.20f);
		color(ImGuiCol_FrameBgHovered, 0.18f, 0.20f, 0.25f);
		color(ImGuiCol_FrameBgActive, 0.20f, 0.23f, 0.29f);
		color(ImGuiCol_Button, 0.16f, 0.18f, 0.23f);
		color(ImGuiCol_ButtonHovered, 0.22f, 0.25f, 0.31f);
		color(ImGuiCol_ButtonActive, 0.26f, 0.29f, 0.36f);
		color(ImGuiCol_Header, 0.14f, 0.16f, 0.20f);
		color(ImGuiCol_HeaderHovered, 0.18f, 0.20f, 0.25f);
		color(ImGuiCol_HeaderActive, 0.20f, 0.23f, 0.29f);
		color(ImGuiCol_Tab, 0.10f, 0.11f, 0.14f);
		color(ImGuiCol_TabHovered, 0.17f, 0.53f, 0.97f);
		color(ImGuiCol_TabActive, 0.10f, 0.44f, 0.90f);
		color(ImGuiCol_CheckMark, kAccent.x, kAccent.y, kAccent.z);
		color(ImGuiCol_SliderGrab, kAccent.x, kAccent.y, kAccent.z);
		color(ImGuiCol_SliderGrabActive, kAccentHover.x, kAccentHover.y, kAccentHover.z);
		color(ImGuiCol_PlotHistogram, kAccent.x, kAccent.y, kAccent.z);
		color(ImGuiCol_ScrollbarBg, 0.07f, 0.08f, 0.10f, 0.f);
		color(ImGuiCol_ScrollbarGrab, 0.22f, 0.25f, 0.31f);
	}

	void PopTheme()
	{
		ImGui::PopStyleColor(gThemeColors);
		ImGui::PopStyleVar(gThemeVars);
	}

	// The main action button on a screen, in the accent color.
	bool PrimaryButton(const char* label)
	{
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.44f, 0.90f, 1.f));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.17f, 0.53f, 0.97f, 1.f));
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.07f, 0.37f, 0.80f, 1.f));
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 1.f));
		bool pressed = ImGui::Button(label);
		ImGui::PopStyleColor(4);
		return pressed;
	}

	// An on/off switch drawn as a button, so it's obvious what state it's in.
	bool ToggleButton(const char* name, bool on)
	{
		const std::string label = std::string(name) + (on ? ":  ON" : ":  OFF");
		if (on) return PrimaryButton(label.c_str());
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.75f, 0.78f, 0.84f, 1.f));
		bool pressed = ImGui::Button(label.c_str());
		ImGui::PopStyleColor();
		return pressed;
	}

	// Keys offered for opening the window. F2 and F6 are left out because BakkesMod uses them itself.
	const char* const kOpenKeys[] = { "F3", "F4", "F5", "F7", "F8", "F9", "F10", "F11", "F12", "Home", "End", "Insert", "PageUp", "PageDown" };
	const int kOpenKeyCount = (int)(sizeof(kOpenKeys) / sizeof(kOpenKeys[0]));

	// Status text that wraps instead of running off the side of the window.
	void StatusLine(const std::string& text, bool isError)
	{
		if (text.empty()) return;
		ImGui::PushStyleColor(ImGuiCol_Text, isError ? kBad : kGood);
		ImGui::TextWrapped("%s", text.c_str());
		ImGui::PopStyleColor();
	}

	// Folder names like "Air_Dribble_Hoops" read better as "Air Dribble Hoops".
	std::string PrettyName(std::string s)
	{
		std::replace(s.begin(), s.end(), '_', ' ');
		for (size_t pos; (pos = s.find("  ")) != std::string::npos;) s.erase(pos, 1);
		while (!s.empty() && s.front() == ' ') s.erase(s.begin());
		while (!s.empty() && s.back() == ' ') s.pop_back();
		return s;
	}

	void SectionTitle(const char* text)
	{
		ImGui::Spacing();
		ImGui::TextColored(kAccent, "%s", text);
	}
	const char* kModeNames[] = { "Soccar", "Hoops", "Snow Day", "Rumble", "Dropshot", "Heatseeker" };
	const char* kModeClasses[] = { "TAGame.GameInfo_Soccar_TA", "TAGame.GameInfo_Basketball_TA", "TAGame.Gameinfo_Hockey_TA",
	                               "TAGame.GameInfo_Items_TA", "TAGame.GameInfo_Breakout_TA", "TAGame.GameInfo_GodBall_TA" };
	const char* kUserAgent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) WorkshopMapsPlugin/2.0";

	std::string Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
		return s;
	}

	std::string Trim(const std::string& s)
	{
		size_t a = s.find_first_not_of(" \t\r\n");
		if (a == std::string::npos) return "";
		size_t b = s.find_last_not_of(" \t\r\n");
		return s.substr(a, b - a + 1);
	}

	void ReplaceAll(std::string& s, const std::string& from, const std::string& to)
	{
		for (size_t pos = 0; (pos = s.find(from, pos)) != std::string::npos; pos += to.size())
			s.replace(pos, from.size(), to);
	}

	// Makes a string safe to use as a Windows folder name.
	std::string SafeName(const std::string& s)
	{
		std::string out;
		for (unsigned char c : s)
		{
			if (c < 32 || c > 126) continue;
			if (std::string("<>:\"/\\|?*").find((char)c) != std::string::npos) continue;
			out += (char)c;
		}
		out = Trim(out);
		while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
		if (out.size() > 60) out = Trim(out.substr(0, 60));
		return out;
	}

	// Accepts "298", "/298", "maps/298", "https://www.bakkesplugins.com/maps/298?tab=versions", etc.
	std::string ParseMapId(const std::string& raw)
	{
		std::string s = Trim(raw);
		std::string lower = Lower(s);
		size_t start = 0;
		size_t marker = lower.find("maps/");
		if (marker != std::string::npos)
			start = marker + 5;
		else if (lower.find("http") != std::string::npos || lower.find(".com") != std::string::npos)
			return ""; // a link that isn't a map page
		while (start < s.size() && !std::isdigit((unsigned char)s[start])) ++start;

		std::string id;
		for (size_t i = start; i < s.size() && std::isdigit((unsigned char)s[i]); ++i) id += s[i];
		if (id.empty() || id.size() > 9) return "";
		return id;
	}

	// Pulls the first .zip link on the bakkesplugins CDN out of a page, whatever the page layout is.
	std::string FindZipUrl(std::string page)
	{
		ReplaceAll(page, "\\/", "/");
		ReplaceAll(page, "\\u0026", "&");
		ReplaceAll(page, "&amp;", "&");
		const std::string lower = Lower(page);
		for (size_t pos = 0; (pos = lower.find(kCdn, pos)) != std::string::npos; ++pos)
		{
			size_t end = page.find_first_of("\"'<> \\\r\n)", pos);
			if (end == std::string::npos) end = page.size();
			std::string url = page.substr(pos, end - pos);
			std::string path = Lower(url.substr(0, url.find_first_of("?#")));
			if (path.size() > 4 && path.compare(path.size() - 4, 4, ".zip") == 0)
				return url;
		}
		return "";
	}

	std::string FindTitle(const std::string& page)
	{
		std::string title;
		size_t og = page.find("og:title");
		if (og != std::string::npos)
		{
			size_t c = page.find("content=\"", og);
			size_t tagEnd = page.find('>', og);
			if (c != std::string::npos && c < tagEnd)
			{
				c += 9;
				size_t e = page.find('"', c);
				if (e != std::string::npos) title = page.substr(c, e - c);
			}
		}
		if (title.empty())
		{
			size_t a = page.find("<title>");
			size_t b = page.find("</title>");
			if (a != std::string::npos && b != std::string::npos && b > a) title = page.substr(a + 7, b - a - 7);
		}
		ReplaceAll(title, "&amp;", "&");
		ReplaceAll(title, "&#x27;", "'");
		ReplaceAll(title, "&#39;", "'");
		ReplaceAll(title, "&quot;", "");
		// Drop site suffixes like "Map Name - BakkesPlugins"
		for (const char* sep : { " - BakkesPlugins", " | BakkesPlugins" })
		{
			size_t p = title.find(sep);
			if (p != std::string::npos) title.erase(p);
		}
		return Trim(title);
	}

	// Background work that still points at the plugin: threads it started and web requests it's waiting on.
	// Turning the plugin off waits for this to reach zero, so nothing is left running inside it afterwards.
	std::atomic<int> gJobs{ 0 };
	std::atomic<bool> gClosing{ false };
	void BeginJob() { ++gJobs; }
	struct JobDone
	{
		JobDone() = default;
		JobDone(const JobDone&) = delete;
		JobDone& operator=(const JobDone&) = delete;
		~JobDone() { --gJobs; }
	};

	bool IsMapFile(const fs::path& p)
	{
		std::string ext = Lower(p.extension().string());
		return ext == ".upk" || ext == ".udk";
	}

	// Finds the map file inside a folder. The game only loads .upk, so with renameUdk a lone .udk is renamed.
	// That's only done in folders the plugin made itself. Other people's folders are left exactly as they are.
	fs::path FindMapFile(const fs::path& folder, bool renameUdk)
	{
		std::error_code ec;
		fs::path found;
		for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
		{
			if (!it->is_regular_file(ec) || !IsMapFile(it->path())) continue;
			if (Lower(it->path().extension().string()) == ".upk") return it->path();
			if (found.empty()) found = it->path();
		}
		if (!found.empty() && renameUdk)
		{
			fs::path upk = found;
			upk.replace_extension(".upk");
			fs::rename(found, upk, ec);
			if (!ec) found = upk;
		}
		return found;
	}

	// A map that's still a .udk gets renamed the moment it's about to be played, because that's the point
	// where the player has asked for it. Returns the path to load.
	fs::path AsUpk(const fs::path& file)
	{
		if (Lower(file.extension().string()) != ".udk") return file;
		fs::path upk = file;
		upk.replace_extension(".upk");
		std::error_code ec;
		fs::rename(file, upk, ec);
		return ec ? file : upk;
	}

	// Runs a program hidden and waits for it. Returns true if it finished with exit code 0.
	// It waits in short steps, so turning the plugin off doesn't hang on a slow unzip, and a program that
	// runs past ten minutes is stopped, not left going in the background.
	bool RunHidden(std::wstring commandLine)
	{
		STARTUPINFOW si{};
		si.cb = sizeof(si);
		PROCESS_INFORMATION pi{};
		if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
			return false;
		bool finished = false;
		for (int waited = 0; waited < 10 * 60 * 1000 && !gClosing; waited += 200)
		{
			if (WaitForSingleObject(pi.hProcess, 200) == WAIT_OBJECT_0)
			{
				finished = true;
				break;
			}
		}
		if (!finished)
		{
			TerminateProcess(pi.hProcess, 1);
			WaitForSingleObject(pi.hProcess, 5000);
		}
		DWORD code = 1;
		GetExitCodeProcess(pi.hProcess, &code);
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
		return finished && code == 0;
	}

	// Makes a path safe to put between single quotes in a PowerShell command. PowerShell ends a quoted
	// string at a plain apostrophe and at the curly ones too, so every one of them is doubled.
	std::wstring PsQuoted(const std::wstring& text)
	{
		std::wstring out;
		for (wchar_t c : text)
		{
			out += c;
			if (c == L'\'' || c == 0x2018 || c == 0x2019 || c == 0x201A || c == 0x201B) out += c;
		}
		return out;
	}

	// Unpacks a zip into a folder. Windows 10 and 11 ship tar.exe, which unpacks zips. PowerShell is the fallback.
	bool Unzip(const fs::path& zip, const fs::path& dest)
	{
		wchar_t sysDir[MAX_PATH] = {};
		GetSystemDirectoryW(sysDir, MAX_PATH);
		if (RunHidden(L"\"" + std::wstring(sysDir) + L"\\tar.exe\" -xf \"" + zip.wstring() + L"\" -C \"" + dest.wstring() + L"\"")) return true;
		if (gClosing) return false;
		return RunHidden(L"powershell.exe -NoProfile -NonInteractive -Command \"Expand-Archive -Force -LiteralPath '" + PsQuoted(zip.wstring()) +
			L"' -DestinationPath '" + PsQuoted(dest.wstring()) + L"'\"");
	}

	fs::path DefaultMapsDir()
	{
		// RocketLeague.exe lives in <install>\Binaries\Win64
		wchar_t exe[MAX_PATH * 4] = {};
		GetModuleFileNameW(nullptr, exe, (DWORD)std::size(exe));
		return fs::path(exe).parent_path().parent_path().parent_path() / "TAGame" / "CookedPCConsole" / "mods";
	}

	// <install>\TAGame\CookedPCConsole, where the game keeps its own packages.
	fs::path CookedDir()
	{
		return DefaultMapsDir().parent_path();
	}

	// True if the file contains the given text anywhere. Reads in chunks so a 600 MB map doesn't fill memory.
	bool FileContains(const fs::path& file, const std::string& needle)
	{
		std::ifstream in(file, std::ios::binary);
		if (!in || needle.empty()) return false;
		const size_t chunk = 4 * 1024 * 1024;
		std::vector<char> buffer(chunk + needle.size());
		size_t carried = 0;
		while (in)
		{
			in.read(buffer.data() + carried, (std::streamsize)chunk);
			const size_t got = (size_t)in.gcount();
			if (got == 0) break;
			const size_t have = carried + got;
			if (std::search(buffer.begin(), buffer.begin() + have, needle.begin(), needle.end()) != buffer.begin() + have)
				return true;
			carried = (std::min)(needle.size() - 1, have);
			std::copy(buffer.begin() + (have - carried), buffer.begin() + have, buffer.begin());
		}
		return false;
	}

	// Letters and numbers only, so "Air_Dribble_Hoops" and "Air Dribble Hoops" count as the same map.
	std::string NameKey(const std::string& s)
	{
		std::string out;
		for (unsigned char c : s) if (std::isalnum(c)) out += (char)std::tolower(c);
		return out;
	}

	// 79900 -> "79.9K"
	std::string ShortCount(int n)
	{
		char buf[32];
		if (n >= 1000000) snprintf(buf, sizeof(buf), "%.1fM", n / 1000000.0);
		else if (n >= 1000) snprintf(buf, sizeof(buf), "%.1fK", n / 1000.0);
		else snprintf(buf, sizeof(buf), "%d", n);
		return buf;
	}

	// Reads the map list: one map per line, tab separated (see tools/build_index.py).
	std::vector<CatalogEntry> ParseCatalog(const std::string& text)
	{
		std::vector<CatalogEntry> out;
		size_t start = 0;
		while (start < text.size() && out.size() < 5000)
		{
			size_t end = text.find('\n', start);
			if (end == std::string::npos) end = text.size();
			std::string line = text.substr(start, end - start);
			start = end + 1;
			if (!line.empty() && line.back() == '\r') line.pop_back();

			std::vector<std::string> cols;
			size_t a = 0;
			for (;;)
			{
				size_t b = line.find('\t', a);
				if (b == std::string::npos) { cols.push_back(line.substr(a)); break; }
				cols.push_back(line.substr(a, b - a));
				a = b + 1;
			}
			if (cols.size() < 8) continue;
			const auto digits = [](const std::string& s) {
				return !s.empty() && s.size() <= 9 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); });
			};
			if (!digits(cols[0]) || cols[1].empty()) continue;

			CatalogEntry e;
			e.id = std::stoi(cols[0]);
			e.name = cols[1];
			e.author = cols[2];
			e.downloads = digits(cols[3]) ? std::stoi(cols[3]) : 0;
			e.updated = cols[4];
			e.tags = cols[5];
			if (cols[6].rfind(kCdn, 0) == 0 && cols[6].size() < 300) e.image = cols[6];   // pictures only ever come from the site's own file host
			e.description = cols[7];
			e.search = Lower(e.name + " " + e.author + " " + e.tags + " " + e.description);
			if (e.id > 0) out.push_back(std::move(e));
		}
		return out;
	}

	bool IsTextureFile(const fs::path& p)
	{
		const std::string name = Lower(p.filename().string());
		for (const char* t : kTextureFiles)
			if (name == Lower(t)) return true;
		return false;
	}

}

void WorkshopMaps::onLoad()
{
	gClosing = false;
	cvarManager->registerCvar("wm_maps_dir", "", "Workshop maps folder. Empty = <Rocket League>/TAGame/CookedPCConsole/mods");

	// Console shortcuts: "wm_install 298" and "wm_open"
	cvarManager->registerNotifier("wm_install", [this](std::vector<std::string> args) {
		if (args.size() > 1) InstallFromInput(args[1]);
	}, "Install a workshop map by bakkesplugins map number or link", PERMISSION_ALL);
	cvarManager->registerNotifier("wm_open", [this](std::vector<std::string>) {
		cvarManager->executeCommand("togglemenu " + GetMenuName());
	}, "Open the Workshop Maps window", PERMISSION_ALL);

	cvarManager->registerCvar("wm_freeplay", "0", "Load workshop maps in free play mode");
	freeplayMode_ = cvarManager->getCvar("wm_freeplay").getBoolValue();
	// The ball height ring fix. Off until someone turns it on, because it reaches into the game directly.
	cvarManager->registerCvar("wm_ringfix", "0", "Make the game's own ring under the ball show the right height on raised floors");
	ringFix_ = cvarManager->getCvar("wm_ringfix").getBoolValue();
	gameWrapper->HookEvent("Function Engine.GameViewportClient.Tick", [this](std::string) { OnGameTick(); });
	// Only for the log: lets a mismatch after a game update be told apart from a fix that is working.
	gameWrapper->HookEvent("Function Engine.MaterialInstanceConstant.SetScalarParameterValue", [this](std::string) { ringCallSeen_ = true; });
	if (ringFix_) gameWrapper->SetTimeout([this](GameWrapper*) { TurnOffOldRingPlugin(); }, 5.f);

	// The first time the plugin runs, make F3 open the window, but only if F3 isn't doing anything yet.
	// Anyone whose F3 is taken can switch it over with one button in F2 > Plugins > Workshop Maps 2.0.
	cvarManager->registerCvar("wm_openkey_offered", "0", "Set once the plugin has tried to put its window on F3");
	gameWrapper->SetTimeout([this](GameWrapper*) {
		CVarWrapper offered = cvarManager->getCvar("wm_openkey_offered");
		if (offered.IsNull() || offered.getBoolValue()) return;
		offered.setValue(1);
		if (Trim(cvarManager->getBindStringForKey("F3")).empty())
			cvarManager->setBind("F3", "togglemenu " + GetMenuName());
		cvarManager->executeCommand("writeconfig", false);
	}, 3.f);

	// Clean up the leftover file from the last self-update, then see if a newer build exists.
	std::error_code ec;
	fs::remove(gameWrapper->GetBakkesModPath() / "plugins" / "WorkshopMaps2.dll.old", ec);
	CheckForUpdate();

	cvarManager->registerNotifier("wm_spawnball", [this](std::vector<std::string>) { SpawnBall(); },
		"Spawn a ball above your car (host or solo only)", PERMISSION_ALL);

	{
		std::lock_guard<std::mutex> lock(mutex_);
		relays_ = { { "US East", "167.172.254.51", 7700 } };
	}

	EnsureAutoload();
	LoadState();
	CheckLastCrash();
	LoadRingOffMaps();
	RefreshMaps();
	CheckTextures();
}

// Makes the plugin load by itself every time the game starts, so nobody has to type "plugin load" again.
void WorkshopMaps::EnsureAutoload()
{
	const std::string wanted = "plugin load workshopmaps2";
	const fs::path cfg = gameWrapper->GetBakkesModPath() / "cfg" / "plugins.cfg";
	std::vector<std::string> lines;
	bool present = false, changed = false;
	std::error_code ec;
	const bool exists = fs::exists(cfg, ec);
	{
		std::ifstream in(cfg);
		// Other plugins' lines live in this file too. If it's there but can't be read in full, it's left alone.
		if (exists && !in) return;
		std::string line;
		while (std::getline(in, line))
		{
			std::string t = Lower(Trim(line));
			if (t == wanted) present = true;
			if (t == "plugin load workshopmaps") { changed = true; continue; } // the 1.0 name
			lines.push_back(line);
		}
		if (in.bad()) return;
	}
	if (!present) { lines.push_back(wanted); changed = true; }
	if (!changed) return;

	// Written to a second file first and then swapped in, so the real one is never left half written.
	fs::path fresh = cfg;
	fresh += ".wm2new";
	{
		std::ofstream out(fresh, std::ios::trunc);
		for (const std::string& line : lines) out << line << "\n";
		out.flush();
		if (!out)
		{
			out.close();
			fs::remove(fresh, ec);
			cvarManager->log("[WorkshopMaps] Couldn't write plugins.cfg, autoload not set.");
			return;
		}
	}
	fs::rename(fresh, cfg, ec);
	if (ec)
	{
		fs::remove(fresh, ec);
		cvarManager->log("[WorkshopMaps] Couldn't update plugins.cfg, autoload not set.");
	}
}

fs::path WorkshopMaps::BackupDir()
{
	return gameWrapper->GetDataFolder() / "workshopmaps" / "duplicates_backup";
}

// Moves a map folder or file out of the game folder instead of deleting it.
bool WorkshopMaps::MoveToBackup(const fs::path& what)
{
	std::error_code ec;
	fs::path dir = BackupDir();
	fs::create_directories(dir, ec);
	fs::path dest = dir / what.filename();
	for (int n = 2; fs::exists(dest, ec) && n < 500; ++n)
		dest = dir / (what.stem().string() + " (" + std::to_string(n) + ")" + what.extension().string());
	fs::rename(what, dest, ec);
	if (!ec) return true;
	// Different drive: copy, then remove the original.
	ec.clear();
	fs::copy(what, dest, fs::copy_options::recursive, ec);
	if (ec) return false;
	fs::remove_all(what, ec);
	return !ec;
}

// Keeps the newest copy of every map and moves the other copies to the backup folder.
int WorkshopMaps::CleanDuplicates()
{
	std::vector<MapEntry> maps;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		maps = maps_;
	}
	const fs::path root = MapsDir();
	std::error_code ec;
	int moved = 0;
	std::vector<bool> done(maps.size(), false);
	for (size_t i = 0; i < maps.size(); ++i)
	{
		if (done[i] || !maps[i].duplicate) continue;
		const std::string key = Lower(maps[i].file.filename().string());
		size_t keep = i;
		std::vector<size_t> group;
		for (size_t j = i; j < maps.size(); ++j)
		{
			if (Lower(maps[j].file.filename().string()) != key) continue;
			group.push_back(j);
			done[j] = true;
			if (fs::last_write_time(maps[j].file, ec) > fs::last_write_time(maps[keep].file, ec)) keep = j;
		}
		for (size_t j : group)
		{
			if (j == keep) continue;
			const MapEntry& m = maps[j];
			bool ownFolder = !m.folder.empty() && m.folder != root && m.folder.parent_path() == root;
			if (MoveToBackup(ownFolder ? m.folder : m.file)) ++moved;
		}
	}
	RefreshMaps();
	return moved;
}

fs::path WorkshopMaps::MapsDir()
{
	CVarWrapper cvar = cvarManager->getCvar("wm_maps_dir");
	std::string custom = cvar.IsNull() ? "" : Trim(cvar.getStringValue());
	fs::path dir = custom.empty() ? DefaultMapsDir() : fs::path(custom);
	std::error_code ec;
	fs::create_directories(dir, ec);
	return dir;
}

void WorkshopMaps::SetStatus(const std::string& text, bool isError)
{
	std::lock_guard<std::mutex> lock(mutex_);
	status_ = text;
	statusIsError_ = isError;
	if (cvarManager) cvarManager->log("[WorkshopMaps] " + text);
}

void WorkshopMaps::RefreshMaps()
{
	std::vector<MapEntry> found;
	std::error_code ec;
	fs::path dir = MapsDir();
	for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
	{
		if (it->is_directory(ec))
		{
			const std::string folderName = Lower(it->path().filename().string());
			if (folderName == "acplugin") continue; // AlphaConsole's own files, not a map
			if (folderName.size() > std::strlen(kInstallingSuffix) && folderName.rfind(kInstallingSuffix) == folderName.size() - std::strlen(kInstallingSuffix)) continue; // still unpacking
			std::error_code markEc;
			const bool ours = fs::exists(it->path() / "mapname.txt", markEc);   // the plugin leaves this file in every folder it makes
			fs::path file = FindMapFile(it->path(), ours);
			if (file.empty()) continue;
			MapEntry entry;
			entry.name = PrettyName(it->path().filename().string());
			entry.file = file;
			entry.folder = it->path();
			std::ifstream nameFile(it->path() / "mapname.txt");
			std::string saved;
			if (nameFile && std::getline(nameFile, saved) && !Trim(saved).empty()) entry.name = Trim(saved);
			std::ifstream idFile(it->path() / "mapid.txt");
			std::string savedId;
			if (idFile && std::getline(idFile, savedId)) entry.id = Trim(savedId);
			found.push_back(entry);
		}
		else if (it->is_regular_file(ec) && IsMapFile(it->path()))
		{
			MapEntry entry;
			entry.name = PrettyName(it->path().stem().string());
			entry.file = it->path();
			found.push_back(entry);
		}
	}
	std::sort(found.begin(), found.end(), [](const MapEntry& a, const MapEntry& b) { return Lower(a.name) < Lower(b.name); });
	// The game finds maps by file name, so two copies with the same file name confuse it and can crash it.
	for (size_t i = 0; i < found.size(); ++i)
		for (size_t j = i + 1; j < found.size(); ++j)
			if (Lower(found[i].file.filename().string()) == Lower(found[j].file.filename().string()))
				found[i].duplicate = found[j].duplicate = true;

	std::lock_guard<std::mutex> lock(mutex_);
	maps_ = std::move(found);
}

void WorkshopMaps::RefreshZips()
{
	std::vector<std::pair<fs::file_time_type, ZipEntry>> found;
	wchar_t profile[MAX_PATH] = {};
	if (GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH))
	{
		std::error_code ec;
		for (fs::directory_iterator it(fs::path(profile) / "Downloads", ec), end; !ec && it != end; it.increment(ec))
		{
			if (!it->is_regular_file(ec) || Lower(it->path().extension().string()) != ".zip") continue;
			found.push_back({ it->last_write_time(ec), { it->path().filename().string(), it->path() } });
		}
	}
	std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
	if (found.size() > 20) found.resize(20);

	std::lock_guard<std::mutex> lock(mutex_);
	zips_.clear();
	for (auto& item : found) zips_.push_back(item.second);
}

void WorkshopMaps::InstallFromInput(std::string input)
{
	if (busy_) return;
	std::string id = ParseMapId(input);
	if (id.empty())
	{
		SetStatus("That doesn't look like a map number. Type just the number, like 298, or paste the map link.", true);
		return;
	}
	busy_ = true;
	progress_ = 0.f;
	SetStatus("Looking up map number " + id + "...");
	FetchPage(id, 0);
}

void WorkshopMaps::FetchPage(std::string id, int attempt)
{
	CurlRequest req;
	req.url = std::string(kSite) + "/" + id + (attempt == 0 ? "?tab=versions" : "");
	req.verb = "GET";
	req.headers["User-Agent"] = kUserAgent;
	req.headers["Accept"] = "text/html,*/*";

	BeginJob();
	HttpWrapper::SendCurlRequest(req, [this, id, attempt](int code, std::string data) {
		JobDone done;
		std::string zipUrl = code == 200 ? FindZipUrl(data) : "";
		if (zipUrl.empty())
		{
			if (attempt == 0) { FetchPage(id, 1); return; }
			busy_ = false;
			if (code == 404)
				SetStatus("Map " + id + " doesn't exist on bakkesplugins.com. Double check the number.", true);
			else if (code != 200)
				SetStatus("Couldn't reach bakkesplugins.com (error " + std::to_string(code) + "). Download the zip in your browser and use 'Install from a zip' below.", true);
			else
				SetStatus("Found map " + id + " but no download link on the page. Download the zip in your browser and use 'Install from a zip' below.", true);
			return;
		}
		DownloadZip(id, FindTitle(data), zipUrl);
	});
}

void WorkshopMaps::DownloadZip(std::string id, std::string title, std::string url)
{
	std::string folderName = SafeName(title);
	if (folderName.empty()) folderName = "Map " + id;
	SetStatus("Downloading " + folderName + "...");

	std::error_code ec;
	fs::path tmpDir = gameWrapper->GetDataFolder() / "workshopmaps";
	fs::create_directories(tmpDir, ec);
	fs::path zipPath = tmpDir / ("map_" + id + ".zip");
	fs::remove(zipPath, ec);

	CurlRequest req;
	req.url = url;
	req.verb = "GET";
	req.headers["User-Agent"] = kUserAgent;
	req.progress_function = [this](double total, double now, double, double) {
		if (total > 0) progress_ = (float)(now / total);
	};

	BeginJob();
	HttpWrapper::SendCurlRequest(req, zipPath.wstring(), [this, id, folderName, zipPath](int code, std::wstring) {
		JobDone done;
		std::error_code ec;
		std::string error;
		if (code != 200)
			error = "Download failed (error " + std::to_string(code) + ").";
		else if (!fs::exists(zipPath, ec) || fs::file_size(zipPath, ec) == 0)
			error = "Download came back empty.";
		else
		{
			SetStatus("Unpacking " + folderName + "...");
			fs::path fresh;
			if (InstallZip(zipPath, folderName, error, &fresh))
			{
				std::ofstream(fresh / "mapid.txt") << id;

				// This was a reinstall over an old copy: move the old one to the backup folder so only the fresh
				// one is left, and remember the pair so its favorite star can follow it.
				fs::path old;
				{
					std::lock_guard<std::mutex> lock(mutex_);
					if (replaceId_ == id) old = replaceOld_;
				}
				if (!old.empty())
				{
					const fs::path root = fresh.parent_path();
					const fs::path oldFolder = old.parent_path();
					const bool sameFolder = oldFolder == fresh;
					if (!sameFolder && fs::exists(old, ec))
						MoveToBackup(oldFolder != root && oldFolder.parent_path() == root ? oldFolder : old);
					std::lock_guard<std::mutex> lock(mutex_);
					replaced_.push_back({ old.string(), fresh });
				}
			}
		}
		{
			std::lock_guard<std::mutex> lock(mutex_);
			if (replaceId_ == id) { replaceId_.clear(); replaceOld_.clear(); }
		}
		fs::remove(zipPath, ec);
		busy_ = false;
		if (!error.empty()) { SetStatus(error, true); return; }
		RefreshMaps();
		SetStatus("Installed " + folderName + " (map " + id + "). Hit Play next to it in the list.");
	});
}

bool WorkshopMaps::InstallZip(const fs::path& zip, const std::string& folderNameRaw, std::string& error, fs::path* installedFolder)
{
	std::string folderName = SafeName(folderNameRaw);
	if (folderName.empty()) { error = "Bad map name."; return false; }

	// The maps folder is read once here. Changing it in Settings mid-install can't split the install in two.
	std::error_code ec;
	const fs::path root = MapsDir();
	const fs::path target = root / folderName;

	// Unpack next to where the map is going, under a name the map list skips. The copy that's already
	// installed isn't touched until the new one has unpacked and has a map file in it.
	const fs::path staging = root / (folderName + kInstallingSuffix);
	fs::remove_all(staging, ec);
	ec.clear();
	fs::create_directories(staging, ec);
	if (ec) { error = "Couldn't create " + staging.string() + ". If Rocket League is in Program Files, try running it once as admin or pick another maps folder in Settings."; return false; }

	const bool ok = Unzip(zip, staging);
	fs::path mapFile = ok ? FindMapFile(staging, true) : fs::path();
	if (mapFile.empty())
	{
		fs::remove_all(staging, ec);
		error = ok ? "That zip doesn't have a map file (.upk or .udk) in it." : "Couldn't unpack the zip.";
		return false;
	}
	std::ofstream(staging / "mapname.txt") << folderNameRaw;

	// Now swap. The old copy moves to the backup folder, so one earlier copy of every map can be got back.
	if (fs::exists(target, ec))
	{
		fs::remove_all(BackupDir() / target.filename(), ec);   // only the most recent earlier copy is kept
		if (!MoveToBackup(target))
		{
			fs::remove_all(staging, ec);
			error = "Couldn't move the old copy of this map out of the way, so it was left as it is. If that map is loaded right now, leave it and try again.";
			return false;
		}
	}
	ec.clear();
	const fs::path inStaging = fs::relative(mapFile, staging, ec);
	ec.clear();
	fs::rename(staging, target, ec);
	if (ec)
	{
		error = "The map unpacked but couldn't be put in place (" + ec.message() + "). The earlier copy is in " + BackupDir().string() + ".";
		fs::remove_all(staging, ec);
		return false;
	}
	mapFile = inStaging.empty() ? FindMapFile(target, true) : target / inStaging;
	if (installedFolder) *installedFolder = target;

	std::ofstream(target / "mapname.txt") << folderNameRaw;

	// If an older copy of this same map is sitting in another folder, move it out so the game only sees one.
	RefreshMaps();
	std::vector<MapEntry> maps;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		maps = maps_;
	}
	const std::string key = Lower(mapFile.filename().string());
	for (const MapEntry& m : maps)
	{
		if (Lower(m.file.filename().string()) != key || m.folder == target) continue;
		bool ownFolder = !m.folder.empty() && m.folder != root && m.folder.parent_path() == root;
		MoveToBackup(ownFolder ? m.folder : m.file);
	}
	return true;
}

void WorkshopMaps::LoadMap(const MapEntry& map)
{
	MarkPlayed(map);
	beaconOn_ = false;
	room_.RequestStop();   // and so is its room, or the code would keep working with no game behind it
	const fs::path file = AsUpk(map.file);
	if (file != map.file) RefreshMaps();
	const auto boostIt = mapBoost_.find(map.file.string());
	const int boost = boostIt == mapBoost_.end() ? 0 : boostIt->second;
	const std::string expect = Lower(file.stem().string());
	gameWrapper->Execute([this, boost, expect](GameWrapper*) {
		++freeRoamGen_;   // playing solo now, so a hosted game is over
		// The boost this map should be played with takes hold once the map is up (see KeepMapBoost).
		boostNow_ = 0;
		boostPending_ = boost > 0 ? boost : -1;
		boostExpect_ = expect;
		boostFrom_ = Lower(gameWrapper->GetCurrentMap());
		boostPendingAt_ = std::chrono::steady_clock::now();
	});
	if (freeplayMode_)
	{
		// Same game mode the real Free Play uses, so the ball and your own free play bindings come with it.
		std::string arena = file.string();
		std::replace(arena.begin(), arena.end(), '/', '\\');
		std::string command = "start " + arena + "?Game=TAGame.GameInfo_Tutorial_TA?GameTags=Freeplay";
		gameWrapper->Execute([this, command](GameWrapper*) { gameWrapper->ExecuteUnrealCommand(command); });
		return;
	}
	std::string path = file.generic_string();
	gameWrapper->Execute([this, path](GameWrapper*) {
		cvarManager->executeCommand("load_workshop \"" + path + "\"");
	});
}

void WorkshopMaps::CheckForUpdate(bool manual)
{
#ifdef WM_NO_SELF_UPDATE
	// Built for a store that reviews every update (bakkesplugins.com). This build never fetches a newer
	// copy of itself, updates come through the store.
	(void)manual;
	return;
#else
	if (WM_BUILD <= 0) return; // local test build
	// Runs at game start and every time the window opens, but no more than once a minute.
	// The Check for updates button skips that wait.
	const auto now = std::chrono::steady_clock::now();
	const bool checkedBefore = lastUpdateCheck_.time_since_epoch().count() != 0;
	if (checkedBefore && now - lastUpdateCheck_ < std::chrono::seconds(manual ? 3 : 60)) return;
	lastUpdateCheck_ = now;

	const auto readBuild = [](int code, const std::string& data) -> int {
		const std::string text = Trim(data);
		if (code != 200 || text.empty() || text.size() > 9) return 0;
		if (!std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c); })) return 0;
		return std::stoi(text);
	};
	const auto askRawFile = [this, readBuild, manual]() {
		CurlRequest req;
		req.url = std::string(kUpdateBase) + "version.txt";
		req.verb = "GET";
		BeginJob();
		HttpWrapper::SendCurlRequest(req, [this, readBuild, manual](int code, std::string data) {
			JobDone done;
			const int build = readBuild(code, data);
			if (build > 0) latestBuild_ = build;
			if (manual) updateCheck_ = build > 0 ? 2 : 3;
		});
	};

	if (!manual)
	{
		askRawFile();
		return;
	}
	// Pressed by hand: ask GitHub directly so a build from a minute ago shows up, and fall back to the
	// normal file if GitHub says no (it only allows so many of these an hour).
	updateCheck_ = 1;
	CurlRequest req;
	req.url = kUpdateApiUrl;
	req.verb = "GET";
	req.headers["User-Agent"] = kUserAgent;
	req.headers["Accept"] = "application/vnd.github.raw";
	BeginJob();
	HttpWrapper::SendCurlRequest(req, [this, readBuild, askRawFile](int code, std::string data) {
		JobDone done;
		const int build = readBuild(code, data);
		if (build <= 0)
		{
			askRawFile();
			return;
		}
		latestBuild_ = build;
		updateCheck_ = 2;
	});
#endif
}

// Finds an installed map in the Browse list by its name. Returns the map number, or 0 when it isn't there.
// "label" comes back as "Name by Author" so the player can see what it matched before trusting it.
int WorkshopMaps::MatchCatalog(const std::string& mapName, std::string& label)
{
	const std::string key = NameKey(mapName);
	if (key.size() < 4) return 0;
	for (const CatalogName& c : catalogIndex_)
		if (c.key == key) { label = c.label; return c.id; }   // the list is most-downloaded first, so that copy wins a tie
	if (key.size() < 10) return 0;
	// No exact match: accept a name that only differs by extra words on the end, as long as just one map fits.
	const CatalogName* only = nullptr;
	for (const CatalogName& c : catalogIndex_)
	{
		if (c.key.size() < 10) continue;
		if (c.key.rfind(key, 0) != 0 && key.rfind(c.key, 0) != 0) continue;
		if (only) return 0;
		only = &c;
	}
	if (!only) return 0;
	label = only->label;
	return only->id;
}

// Lines a map up to be downloaded fresh through the plugin, replacing the copy that's there now.
void WorkshopMaps::QueueReinstall(const std::string& id, const fs::path& oldFile)
{
	for (const auto& queued : reinstallQueue_) if (queued.second == oldFile) return;
	reinstallQueue_.push_back({ id, oldFile });
}

// Loads the Browse tab's map list. Shows the copy saved last time right away, then grabs the newest one.
void WorkshopMaps::LoadCatalog(bool force)
{
	const fs::path cache = gameWrapper->GetDataFolder() / "workshopmaps" / "maps.tsv";
	if (catalogState_ == 0)
	{
		std::ifstream in(cache, std::ios::binary);
		if (in)
		{
			std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
			std::vector<CatalogEntry> saved = ParseCatalog(text);
			if (!saved.empty())
			{
				std::lock_guard<std::mutex> lock(mutex_);
				catalog_ = std::move(saved);
				++catalogVersion_;
			}
		}
	}

	// Check for a newer list at most every 30 minutes, unless the player hit Refresh.
	const auto now = std::chrono::steady_clock::now();
	const bool fetchedBefore = lastCatalogFetch_.time_since_epoch().count() != 0;
	if (catalogState_ == 1) return;
	if (!force && fetchedBefore && now - lastCatalogFetch_ < std::chrono::minutes(30)) return;
	lastCatalogFetch_ = now;

	bool haveList = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		haveList = !catalog_.empty();
	}
	catalogState_ = 1;
	CurlRequest req;
	req.url = kCatalogUrl;
	req.verb = "GET";
	BeginJob();
	HttpWrapper::SendCurlRequest(req, [this, cache, haveList](int code, std::string data) {
		JobDone done;
		std::vector<CatalogEntry> fresh = code == 200 ? ParseCatalog(data) : std::vector<CatalogEntry>();
		if (fresh.empty())
		{
			// Keep showing the saved list if there is one.
			catalogState_ = haveList ? 2 : 3;
			return;
		}
		std::error_code ec;
		fs::create_directories(cache.parent_path(), ec);
		std::ofstream(cache, std::ios::binary | std::ios::trunc) << data;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			catalog_ = std::move(fresh);
			++catalogVersion_;
		}
		catalogState_ = 2;
	});
}

// Downloads the newest build next to the running plugin and swaps the files. Windows lets a loaded dll be renamed,
// so the old one is moved aside and removed on the next start.
void WorkshopMaps::InstallUpdate()
{
	if (updating_.exchange(true)) return;
	SetStatus("Downloading the update...");
	const fs::path plugins = gameWrapper->GetBakkesModPath() / "plugins";
	const fs::path current = plugins / "WorkshopMaps2.dll";
	const fs::path incoming = plugins / "WorkshopMaps2.dll.new";
	const fs::path old = plugins / "WorkshopMaps2.dll.old";
	std::error_code ec;
	fs::remove(incoming, ec);

	CurlRequest req;
	req.url = std::string(kUpdateBase) + "WorkshopMaps2.dll";
	req.verb = "GET";
	BeginJob();
	HttpWrapper::SendCurlRequest(req, incoming.wstring(), [this, current, incoming, old](int code, std::wstring) {
		JobDone done;
		std::error_code ec;
		bool valid = code == 200 && fs::exists(incoming, ec) && fs::file_size(incoming, ec) > 100 * 1024;
		if (valid)
		{
			char magic[2] = {};
			std::ifstream(incoming, std::ios::binary).read(magic, 2);
			valid = magic[0] == 'M' && magic[1] == 'Z';
		}
		if (!valid)
		{
			fs::remove(incoming, ec);
			updating_ = false;
			SetStatus("Update download failed. Try again in a few minutes.", true);
			return;
		}
		fs::remove(old, ec);
		ec.clear();
		fs::rename(current, old, ec);
		if (!ec)
		{
			fs::rename(incoming, current, ec);
			if (ec)
			{
				// The new file wouldn't go in. Put the working one back so the plugin is still there next launch.
				std::error_code back;
				fs::rename(old, current, back);
			}
		}
		updating_ = false;
		if (ec)
		{
			fs::remove(incoming, ec);
			SetStatus("Couldn't swap in the update, so nothing was changed. Try again after restarting Rocket League.", true);
			return;
		}
		updated_ = true;
		SetStatus("Updated. Restart Rocket League to finish.");
	});
}

// Counts missing workshop texture files and finds copies sitting in the wrong place.
void WorkshopMaps::CheckTextures()
{
	const fs::path root = CookedDir();
	std::error_code ec;
	int missing = 0;
	for (const char* name : kTextureFiles)
		if (!fs::exists(root / name, ec)) ++missing;

	// The game finds packages by file name, so a second copy anywhere under this folder causes
	// "Ambiguous package name" popups. Some map downloads bundle their own copies.
	std::vector<fs::path> dupes;
	for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
	{
		if (!it->is_regular_file(ec) || it->path().parent_path() == root) continue;
		if (IsTextureFile(it->path())) dupes.push_back(it->path());
	}

	texturesMissing_ = missing;
	std::lock_guard<std::mutex> lock(mutex_);
	textureDupes_ = std::move(dupes);
}

// One-click textures: downloads the textures pack from bakkesplugins the same way a map is downloaded, then
// installs it. Only the known texture files are copied, and only the ones the game is missing.
void WorkshopMaps::DownloadTextures()
{
	if (texturesBusy_ || textureDownload_.exchange(true)) return;
	textureProgress_ = 0.f;
	SetStatus("Getting the workshop textures...");
	const fs::path dir = gameWrapper->GetDataFolder() / "workshopmaps";
	const fs::path zip = dir / "workshop_textures.zip";
	const std::string failed = "Couldn't get the textures automatically. Use \"Download in browser\" instead.";

	CurlRequest req;
	req.url = std::string(kSite) + "/" + std::to_string(kTexturesMapId) + "?tab=versions";
	req.verb = "GET";
	req.headers["User-Agent"] = kUserAgent;
	req.headers["Accept"] = "text/html,*/*";
	BeginJob();
	HttpWrapper::SendCurlRequest(req, [this, dir, zip, failed](int code, std::string data) {
		JobDone done;
		const std::string zipUrl = code == 200 ? FindZipUrl(data) : "";
		if (zipUrl.empty())
		{
			textureDownload_ = false;
			SetStatus(failed, true);
			return;
		}
		std::error_code ec;
		fs::create_directories(dir, ec);
		fs::remove(zip, ec);
		SetStatus("Downloading the workshop textures...");
		CurlRequest dl;
		dl.url = zipUrl;
		dl.verb = "GET";
		dl.headers["User-Agent"] = kUserAgent;
		dl.progress_function = [this](double total, double now, double, double) {
			if (total > 0) textureProgress_ = (float)(now / total);
		};
		BeginJob();
		HttpWrapper::SendCurlRequest(dl, zip.wstring(), [this, zip, failed](int code, std::wstring) {
			JobDone done;
			std::error_code ec;
			textureDownload_ = false;
			if (code != 200 || !fs::exists(zip, ec) || fs::file_size(zip, ec) == 0)
			{
				fs::remove(zip, ec);
				SetStatus(failed, true);
				return;
			}
			InstallTexturesFromZip(zip);
		});
	});
}

// Unpacks a downloaded textures zip and copies the files the game is missing into place.
void WorkshopMaps::InstallTexturesFromZip(const fs::path& zip)
{
	if (texturesBusy_.exchange(true)) return;
	SetStatus("Installing workshop textures...");
	const fs::path tmp = gameWrapper->GetDataFolder() / "workshopmaps" / "textures_tmp";
	BeginJob();
	std::thread([this, zip, tmp]() {
		JobDone done;
		std::error_code ec;
		fs::remove_all(tmp, ec);
		fs::create_directories(tmp, ec);

		const bool ok = Unzip(zip, tmp);

		const fs::path root = CookedDir();
		int found = 0, installed = 0, failed = 0;
		if (ok)
		{
			for (fs::recursive_directory_iterator it(tmp, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
			{
				if (!it->is_regular_file(ec) || !IsTextureFile(it->path())) continue;
				++found;
				const fs::path dest = root / it->path().filename();
				std::error_code copyEc;
				if (fs::exists(dest, copyEc)) continue;
				fs::copy_file(it->path(), dest, copyEc);
				if (copyEc) ++failed; else ++installed;
			}
		}
		fs::remove_all(tmp, ec);
		if (zip.parent_path() == tmp.parent_path()) fs::remove(zip, ec);   // a zip the plugin downloaded itself, not one of the player's
		CheckTextures();
		texturesBusy_ = false;

		if (!ok)
			SetStatus("Couldn't unpack " + zip.filename().string() + ".", true);
		else if (found == 0)
			SetStatus(zip.filename().string() + " doesn't have the workshop textures in it.", true);
		else if (failed > 0)
			SetStatus("Couldn't copy textures into the game folder. Start Rocket League as administrator once and try again.", true);
		else
			SetStatus("Workshop textures installed (" + std::to_string(installed) + " files). Restart Rocket League so maps pick them up.");
	}).detach();
}

// While textures are missing, watch the Downloads folder for a textures zip and install it by itself.
void WorkshopMaps::PollTextureZip()
{
	// Only after "Download in browser" was pressed, only for a while, and only a zip that showed up since.
	// Otherwise any old zip in Downloads with "texture" in its name would get unpacked without being asked.
	if (texturesMissing_ == 0 || texturesBusy_ || !textureWatch_) return;
	const double now = ImGui::GetTime();
	if (now - textureWatchSince_ > 20 * 60.0) { textureWatch_ = false; return; }
	if (now - lastTexturePoll_ < 3.0) return;
	lastTexturePoll_ = now;

	wchar_t profile[MAX_PATH] = {};
	if (!GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH)) return;
	std::error_code ec;
	fs::path best;
	fs::file_time_type bestTime{};
	for (fs::directory_iterator it(fs::path(profile) / "Downloads", ec), end; !ec && it != end; it.increment(ec))
	{
		if (!it->is_regular_file(ec) || Lower(it->path().extension().string()) != ".zip") continue;
		if (Lower(it->path().filename().string()).find("texture") == std::string::npos) continue;
		if (std::find(triedTextureZips_.begin(), triedTextureZips_.end(), it->path()) != triedTextureZips_.end()) continue;
		const auto t = it->last_write_time(ec);
		if (ec || t < textureWatchFrom_) continue;
		if (best.empty() || t > bestTime) { best = it->path(); bestTime = t; }
	}
	if (best.empty()) return;
	textureWatch_ = false;
	triedTextureZips_.push_back(best);
	InstallTexturesFromZip(best);
}

// Puts each texture file in the one place the game expects and moves extra copies to the backup folder.
int WorkshopMaps::FixTextureDuplicates()
{
	std::vector<fs::path> dupes;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		dupes = textureDupes_;
	}
	const fs::path root = CookedDir();
	int fixed = 0;
	for (const fs::path& dupe : dupes)
	{
		std::error_code ec;
		const fs::path home = root / dupe.filename();
		if (!fs::exists(home, ec))
		{
			fs::rename(dupe, home, ec); // the game was missing this one, so this copy becomes the real one
			if (!ec) ++fixed;
		}
		else if (MoveToBackup(dupe))
			++fixed;
	}
	CheckTextures();
	RefreshMaps();
	return fixed;
}

// Looks for a virtual LAN app (Radmin VPN, ZeroTier, Tailscale, Hamachi) and this PC's address inside it.
// Friends on the same virtual network can join with that address and nobody has to touch a router.
void WorkshopMaps::RefreshVlans()
{
	std::vector<std::pair<std::string, std::string>> found;
	ULONG size = 16 * 1024;
	std::vector<unsigned char> buffer(size);
	const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS;
	std::string local;
	ULONG result = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
	if (result == ERROR_BUFFER_OVERFLOW)
	{
		buffer.resize(size);
		result = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
	}
	if (result == NO_ERROR)
	{
		for (IP_ADAPTER_ADDRESSES* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); a; a = a->Next)
		{
			if (a->OperStatus != IfOperStatusUp) continue;
			std::wstring text = std::wstring(a->Description ? a->Description : L"") + L" " + (a->FriendlyName ? a->FriendlyName : L"");
			std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return (wchar_t)std::towlower(c); });
			const char* label = nullptr;
			if (text.find(L"radmin") != std::wstring::npos) label = "Radmin VPN";
			else if (text.find(L"zerotier") != std::wstring::npos) label = "ZeroTier";
			else if (text.find(L"tailscale") != std::wstring::npos) label = "Tailscale";
			else if (text.find(L"hamachi") != std::wstring::npos) label = "Hamachi";
			// Anything else that's a real connection to a router (it has a gateway) is the home network.
			const bool homeNetwork = !label && a->IfType != IF_TYPE_SOFTWARE_LOOPBACK && a->FirstGatewayAddress != nullptr;
			if (!label && !homeNetwork) continue;
			for (IP_ADAPTER_UNICAST_ADDRESS* u = a->FirstUnicastAddress; u; u = u->Next)
			{
				sockaddr* sa = u->Address.lpSockaddr;
				if (!sa || sa->sa_family != AF_INET) continue;
				char ip[64] = {};
				if (!inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(sa)->sin_addr, ip, sizeof(ip))) break;
				if (label) found.push_back({ label, ip });
				else
				{
					// Only the address ranges home routers hand out: 192.168.x.x, 10.x.x.x and 172.16 to 172.31.
					const std::string text = ip;
					int second = 0;
					if (text.rfind("172.", 0) == 0) second = std::atoi(text.c_str() + 4);
					const bool isPrivate = text.rfind("192.168.", 0) == 0 || text.rfind("10.", 0) == 0 || (second >= 16 && second <= 31);
					if (isPrivate && local.empty()) local = text;
				}
				break;
			}
		}
	}
	std::lock_guard<std::mutex> lock(mutex_);
	vlans_ = std::move(found);
	localIp_ = local;
}

// Hosting runs the map as a real match, and match mode needs the map's center-field marker for kickoffs,
// ball spawns and goal indicators. Maps built only for solo practice often leave it out, and the game
// crashes a few seconds into a hosted match on those. Returns 0 while checking, 1 if the map has it, 2 if not.
int WorkshopMaps::MatchReadyState(const fs::path& mapFile)
{
	// Size and date go into the key, so a reinstalled or replaced map gets checked again.
	std::error_code ec;
	const auto size = fs::file_size(mapFile, ec);
	const auto stamp = fs::last_write_time(mapFile, ec).time_since_epoch().count();
	const std::string key = mapFile.string() + "|" + std::to_string(size) + "|" + std::to_string(stamp);
	{
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = matchReady_.find(key);
		if (it != matchReady_.end()) return it->second;
		matchReady_[key] = 0;
	}
	BeginJob();
	std::thread([this, mapFile, key]() {
		JobDone done;
		const bool ready = FileContains(mapFile, "Pylon_Soccar_TA");
		std::lock_guard<std::mutex> lock(mutex_);
		matchReady_[key] = ready ? 1 : 2;
	}).detach();
	return 0;
}

// Starts a real match on the map that friends can connect to. Same approach Rocket Plugin uses.
void WorkshopMaps::HostGame(const MapEntry& map)
{
	MarkPlayed(map);
	room_.RequestStop();   // a room belongs to one hosted game. Hosting again, any way at all, ends the last one's room
	const fs::path file = AsUpk(map.file);
	if (file != map.file) RefreshMaps();
	std::string arena = file.string();
	std::replace(arena.begin(), arena.end(), '/', '\\');
	int players = std::clamp(hostPlayers_, 2, 8) & ~1;
	const bool freeRoam = hostFreeRoam_;
	// Free roam can't be a real Free Play session, because those are one player only. It runs on the plain
	// mode with the match rules switched off instead, starting with the game's own unlimited boost setting.
	std::string command = "open " + arena + "?Playtest?game=" + kModeClasses[freeRoam ? 0 : hostMode_] +
		"?GameTags=BotsNone,PlayerCount" + std::to_string(players) +
		// The game's own Online Free Play is this same mode started with these two settings (read from the
		// game's log of a real session). Whether a home-hosted game honors them is what the switch is there to test.
		(!freeRoam ? "" : hostOnlineFreeplay_ ? ",UnlimitedBoosterOFP,ResetStandardOFP" : ",UnlimitedBooster") +
		"?NumPublicConnections=10?NumOpenPublicConnections=10?Lan?Listen";
	const std::string mapId = map.id, mapName = map.name;
	gameWrapper->Execute([this, command, freeRoam, mapId, mapName](GameWrapper*) {
		const int generation = ++freeRoamGen_;   // stops the loop left over from an earlier hosted game
		freeRoamMap_.clear();

		// Let people on the same network find this game with one button instead of a code.
		const auto clean = [](std::string s) {
			std::string out;
			for (unsigned char c : s) if (c >= 32 && c < 127 && c != '|') out += (char)c;
			return out.substr(0, 60);
		};
		UnrealStringWrapper playerName = gameWrapper->GetPlayerName();
		const std::string hostName = playerName.IsNull() ? std::string() : playerName.ToString();
		{
			std::lock_guard<std::mutex> lock(mutex_);
			beaconReply_ = "WM2!|" + std::to_string(kPort) + "|" + clean(mapId) + "|" + clean(mapName) + "|" + clean(hostName);
		}
		beaconOn_ = true;
		if (!beaconThread_.exchange(true)) std::thread([this]() { AnswerGameSearches(); }).detach();

		gameWrapper->ExecuteUnrealCommand(command);
		gameWrapper->SetTimeout([this, generation, freeRoam](GameWrapper*) { HostTick(generation, 0, freeRoam); }, 3.f);
	});
	SetStatus("Hosting " + map.name + (freeRoam ? " in free roam." : ".") + " Send your friends the join code.");
}

// Runs twice a second on the host for as long as the hosted game lasts. It notices when the game is over, so
// the PC stops answering network searches, and with Free roam on it keeps the clock off and everyone's boost
// full so a group can run rings and obstacle maps together without a match getting in the way.
void WorkshopMaps::HostTick(int generation, int waited, bool freeRoam)
{
	if (generation != freeRoamGen_) return;   // a newer game took over
	ServerWrapper server = gameWrapper->GetGameEventAsServer();
	const std::string map = gameWrapper->GetCurrentMap();
	if (server.IsNull() || map.empty())
	{
		// Still loading. Give up after two minutes, or as soon as the game we were running is gone.
		if (!freeRoamMap_.empty() || waited > 240)
		{
			beaconOn_ = false;
			room_.RequestStop();
			return;
		}
	}
	else
	{
		if (freeRoamMap_.empty()) freeRoamMap_ = map;
		if (map != freeRoamMap_)
		{
			beaconOn_ = false;   // the host moved on to another map, this game is over
			room_.RequestStop();
			return;
		}
		if (freeRoam)
		{
			server.SetbUnlimitedTime(1);       // no clock
			server.SetbDisableGoalDelay(1);    // a ball in a goal doesn't stop play for a replay and a new kickoff
			ArrayWrapper<CarWrapper> cars = server.GetCars();
			for (int i = 0; i < cars.Count(); ++i)
			{
				CarWrapper car = cars.Get(i);
				if (car.IsNull()) continue;
				BoostWrapper boost = car.GetBoostComponent();
				if (boost.IsNull()) continue;
				boost.SetBoostAmount(1.f);
				boost.ClientGiveBoost(0.f);
			}
		}
	}
	gameWrapper->SetTimeout([this, generation, waited, freeRoam](GameWrapper*) { HostTick(generation, waited + 1, freeRoam); }, 0.5f);
}

// Host side of "Find games on my network". While a game is being hosted, this waits for the question "WM2?"
// from other PCs on the local network and answers with the port, map and host name. It runs on its own
// thread and ends as soon as hosting does.
void WorkshopMaps::AnswerGameSearches()
{
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { beaconThread_ = false; return; }
	SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (sock != INVALID_SOCKET)
	{
		BOOL yes = TRUE;
		setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
		sockaddr_in me{};
		me.sin_family = AF_INET;
		me.sin_addr.s_addr = htonl(INADDR_ANY);
		me.sin_port = htons(kFindPort);
		if (bind(sock, reinterpret_cast<sockaddr*>(&me), sizeof(me)) == 0)
		{
			while (beaconOn_)
			{
				fd_set readable;
				FD_ZERO(&readable);
				FD_SET(sock, &readable);
				timeval wait{ 0, 300 * 1000 };
				if (select(0, &readable, nullptr, nullptr, &wait) <= 0) continue;
				char buffer[64] = {};
				sockaddr_in from{};
				int fromSize = sizeof(from);
				const int got = recvfrom(sock, buffer, sizeof(buffer) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromSize);
				if (got != 4 || std::memcmp(buffer, "WM2?", 4) != 0) continue;
				std::string reply;
				{
					std::lock_guard<std::mutex> lock(mutex_);
					reply = beaconReply_;
				}
				sendto(sock, reply.c_str(), (int)reply.size(), 0, reinterpret_cast<sockaddr*>(&from), fromSize);
			}
		}
		closesocket(sock);
	}
	WSACleanup();
	beaconThread_ = false;
}

// Joiner side of "Find games on my network". Asks "WM2?" out of every network connection this PC has (home
// router, Radmin and so on) and collects the answers for a second and a half.
void WorkshopMaps::FindLocalGames()
{
	if (findState_.exchange(1) == 1) return;
	BeginJob();
	std::thread([this]() {
		JobDone done;
		std::vector<FoundGame> games;
		WSADATA wsa;
		if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0)
		{
			// One socket per connection, so the question really goes out of each one.
			std::vector<in_addr> mine;
			ULONG size = 16 * 1024;
			std::vector<unsigned char> buffer(size);
			const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
			ULONG result = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
			if (result == ERROR_BUFFER_OVERFLOW)
			{
				buffer.resize(size);
				result = GetAdaptersAddresses(AF_INET, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
			}
			if (result == NO_ERROR)
				for (IP_ADAPTER_ADDRESSES* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); a; a = a->Next)
				{
					if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
					for (IP_ADAPTER_UNICAST_ADDRESS* u = a->FirstUnicastAddress; u; u = u->Next)
					{
						sockaddr* sa = u->Address.lpSockaddr;
						if (sa && sa->sa_family == AF_INET && mine.size() < 16) mine.push_back(reinterpret_cast<sockaddr_in*>(sa)->sin_addr);
					}
				}

			std::vector<SOCKET> socks;
			for (const in_addr& address : mine)
			{
				SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
				if (sock == INVALID_SOCKET) continue;
				BOOL yes = TRUE;
				setsockopt(sock, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&yes), sizeof(yes));
				sockaddr_in me{};
				me.sin_family = AF_INET;
				me.sin_addr = address;
				me.sin_port = 0;
				sockaddr_in everyone{};
				everyone.sin_family = AF_INET;
				everyone.sin_addr.s_addr = htonl(INADDR_BROADCAST);
				everyone.sin_port = htons(kFindPort);
				if (bind(sock, reinterpret_cast<sockaddr*>(&me), sizeof(me)) != 0 ||
					sendto(sock, "WM2?", 4, 0, reinterpret_cast<sockaddr*>(&everyone), sizeof(everyone)) != 4)
				{
					closesocket(sock);
					continue;
				}
				socks.push_back(sock);
			}

			const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
			while (!socks.empty() && std::chrono::steady_clock::now() < deadline && games.size() < 16)
			{
				fd_set readable;
				FD_ZERO(&readable);
				for (SOCKET sock : socks) FD_SET(sock, &readable);
				timeval wait{ 0, 200 * 1000 };
				if (select(0, &readable, nullptr, nullptr, &wait) <= 0) continue;
				for (SOCKET sock : socks)
				{
					if (!FD_ISSET(sock, &readable)) continue;
					char text[256] = {};
					sockaddr_in from{};
					int fromSize = sizeof(from);
					const int got = recvfrom(sock, text, sizeof(text) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromSize);
					if (got < 6 || std::memcmp(text, "WM2!|", 5) != 0) continue;

					// Answer looks like: WM2!|port|map number|map name|host name. Nothing in it is trusted as-is.
					std::vector<std::string> parts;
					std::string piece;
					for (int i = 5; i < got; ++i)
					{
						const unsigned char c = (unsigned char)text[i];
						if (c == '|') { parts.push_back(piece); piece.clear(); }
						else if (c >= 32 && c < 127 && piece.size() < 60) piece += (char)c;
					}
					parts.push_back(piece);
					if (parts.size() < 4) continue;
					const auto digits = [](const std::string& s) {
						return !s.empty() && s.size() <= 9 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c); });
					};
					if (!digits(parts[0]) || std::stoi(parts[0]) < 1 || std::stoi(parts[0]) > 65535) continue;
					char ip[64] = {};
					if (!inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip))) continue;

					FoundGame game;
					game.address = std::string(ip) + ":" + parts[0];
					game.mapId = digits(parts[1]) ? parts[1] : "";
					game.mapName = parts[2].empty() ? "a workshop map" : parts[2];
					game.host = parts[3].empty() ? "Someone" : parts[3];
					bool seen = false;
					for (const FoundGame& g : games)
						if (g.address == game.address || (g.host == game.host && g.mapName == game.mapName && g.mapId == game.mapId)) seen = true;
					if (!seen) games.push_back(game);
				}
			}
			for (SOCKET sock : socks) closesocket(sock);
			WSACleanup();
		}
		{
			std::lock_guard<std::mutex> lock(mutex_);
			foundGames_ = std::move(games);
		}
		findState_ = 2;
	}).detach();
}

// The plugin is being turned off: stop answering network searches and give that thread a moment to finish.
void WorkshopMaps::onUnload()
{
	// Everything running in the background still points at the plugin. Stop what can be stopped, then wait
	// for the rest to finish, so nothing is left running inside the plugin once it's gone. Lookups and
	// searches end in a second or two. A big download can outlast the wait, and that's the one case left.
	gClosing = true;
	ClearRingRunning();   // a normal exit, so the fix isn't blamed for it
	room_.Stop();
	beaconOn_ = false;
	for (int i = 0; i < 120 && (gJobs > 0 || beaconThread_); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

// Join code looks like "73.12.4.9:7777/298". The part after the slash is the map number so the map can be installed first.
void WorkshopMaps::JoinGame(const std::string& codeRaw, const std::string& roomCode, long long hostMapBytes)
{
	std::string code = Trim(codeRaw);
	std::string mapId;
	size_t slash = code.find('/');
	if (slash != std::string::npos)
	{
		mapId = ParseMapId(code.substr(slash + 1));
		code = code.substr(0, slash);
	}
	bool valid = !code.empty() && std::all_of(code.begin(), code.end(), [](unsigned char c) {
		return std::isalnum(c) || c == '.' || c == ':' || c == '-';
	});
	if (!valid)
	{
		SetStatus("That join code doesn't look right. It should look like 73.12.4.9:7777/298", true);
		return;
	}
	if (code.find(':') == std::string::npos) code += ":" + std::to_string(kPort);

	if (!mapId.empty())
	{
		bool have = false;
		fs::path mine;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			for (const MapEntry& m : maps_) if (m.id == mapId) { have = true; mine = m.file; }
		}
		// Same map number but a different file size means one of the two has an older version. The game
		// refuses that join with "Content mismatch", which tells the player nothing, so say it here first.
		if (have && hostMapBytes > 0)
		{
			std::error_code sizeEc;
			const auto myBytes = fs::file_size(mine, sizeEc);
			if (!sizeEc && (long long)myBytes != hostMapBytes)
			{
				SetStatus("You and the host have different versions of this map, and the game won't let you in like that. "
					"Both of you: hit Reinstall next to it on the My Maps tab, restart Rocket League, then try again.", true);
				return;
			}
		}
		if (!have)
		{
			if (busy_)
			{
				SetStatus("You need this map first, and another install is still running. Hit Join again when that one is done.", true);
				return;
			}
			InstallFromInput(mapId);
			// The join picks itself back up once the map is in. See the top of RenderFriendsTab.
			resumeJoin_ = codeRaw;
			resumeRoom_ = roomCode;
			resumeMapId_ = mapId;
			resumeSince_ = ImGui::GetTime();
			SetStatus("You don't have this map yet. Installing it, then joining by itself.");
			return;
		}
	}
	resumeJoin_.clear();
	resumeRoom_.clear();

	// A password typed for one host is never sent to a different one.
	const std::string destination = roomCode.empty() ? code : "room " + roomCode;
	if (!joinPasswordFor_.empty() && joinPasswordFor_ != destination) joinPassword_.clear();
	joinPasswordFor_ = Trim(joinPassword_).empty() ? std::string() : destination;
	// Rocket League protects a hosted game with whatever password the host last used for a private match.
	// Nearly always that's nothing, but when it isn't, the friend has to send the same one.
	std::string password;
	for (unsigned char c : Trim(joinPassword_))
		if (c > 32 && c < 127 && c != '?' && c != '/' && c != '\\' && c != '#' && c != '"' && password.size() < 32) password += (char)c;
	std::string command = "start " + code + "/?Lan?Password=" + password;
	beaconOn_ = false;   // joining someone else, so this PC isn't a host any more
	room_.RequestStop();
	gameWrapper->Execute([this, command](GameWrapper*) {
		++freeRoamGen_;
		gameWrapper->ExecuteUnrealCommand(command);
	});
	SetStatus("Joining " + code + "...");
}

void WorkshopMaps::FindPublicIp()
{
	CurlRequest req;
	req.url = "https://api.ipify.org";
	req.verb = "GET";
	BeginJob();
	HttpWrapper::SendCurlRequest(req, [this](int code, std::string data) {
		JobDone done;
		std::string ip = Trim(data);
		bool ok = code == 200 && !ip.empty() && ip.size() < 46 && std::all_of(ip.begin(), ip.end(), [](unsigned char c) {
			return std::isxdigit(c) || c == '.' || c == ':';
		});
		if (!ok) { SetStatus("Couldn't look up your IP. Search 'what is my ip' in a browser and type it in.", true); return; }
		std::lock_guard<std::mutex> lock(mutex_);
		shareIp_ = ip;
	});
}

// Asks the router (UPnP) to send game traffic on port 7777 to this PC, so friends can connect without manual port forwarding.
void WorkshopMaps::TryOpenPort()
{
	SetStatus("Asking your router to open port 7777...");
	BeginJob();
	std::thread([this]() {
		JobDone done;
		// Find this PC's address on the home network.
		std::wstring localIp;
		WSADATA wsa{};
		if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0)
		{
			SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
			if (sock != INVALID_SOCKET)
			{
				sockaddr_in remote{};
				remote.sin_family = AF_INET;
				remote.sin_port = htons(53);
				inet_pton(AF_INET, "8.8.8.8", &remote.sin_addr);
				sockaddr_in local{};
				int len = sizeof(local);
				if (connect(sock, (sockaddr*)&remote, sizeof(remote)) == 0 && getsockname(sock, (sockaddr*)&local, &len) == 0)
				{
					wchar_t buf[64] = {};
					if (InetNtopW(AF_INET, &local.sin_addr, buf, 64)) localIp = buf;
				}
				closesocket(sock);
			}
			WSACleanup();
		}
		if (localIp.empty()) { SetStatus("Couldn't find this PC's network address.", true); return; }

		const char* failText = "Your router wouldn't open the port automatically. You'll need to forward UDP port 7777 by hand, or use a virtual LAN app.";
		HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		bool ok = false, taken = false;
		IUPnPNAT* nat = nullptr;
		if (SUCCEEDED(CoCreateInstance(__uuidof(UPnPNAT), nullptr, CLSCTX_ALL, __uuidof(IUPnPNAT), (void**)&nat)) && nat)
		{
			IStaticPortMappingCollection* mappings = nullptr;
			if (SUCCEEDED(nat->get_StaticPortMappingCollection(&mappings)) && mappings)
			{
				BSTR proto = SysAllocString(L"UDP");
				BSTR client = SysAllocString(localIp.c_str());
				BSTR desc = SysAllocString(L"Workshop Maps 2.0");
				// If the port is already forwarded, look at where it goes before touching it. A rule pointing at
				// this PC is fine as it is. A rule pointing at another device is somebody else's and stays.
				IStaticPortMapping* existing = nullptr;
				if (SUCCEEDED(mappings->get_Item(kPort, proto, &existing)) && existing)
				{
					BSTR target = nullptr;
					if (SUCCEEDED(existing->get_InternalClient(&target)) && target)
					{
						if (localIp == target) ok = true;
						else taken = true;
						SysFreeString(target);
					}
					existing->Release();
				}
				IStaticPortMapping* mapping = nullptr;
				if (!ok && !taken && SUCCEEDED(mappings->Add(kPort, proto, kPort, client, VARIANT_TRUE, desc, &mapping)) && mapping)
				{
					ok = true;
					mapping->Release();
				}
				SysFreeString(proto);
				SysFreeString(client);
				SysFreeString(desc);
				mappings->Release();
			}
			nat->Release();
		}
		if (SUCCEEDED(init)) CoUninitialize();
		if (ok) SetStatus("Router port 7777 is open. Friends should be able to join with your code.");
		else if (taken) SetStatus("Your router already sends port 7777 to another device on your network, so it was left alone. Use a room code or Radmin instead.", true);
		else SetStatus(failText, true);
	}).detach();
}

// Favorites, last played times, and the last dismissed crash are kept in one small text file.
fs::path WorkshopMaps::StateFile()
{
	return gameWrapper->GetDataFolder() / "workshopmaps" / "state.txt";
}

void WorkshopMaps::LoadState()
{
	std::ifstream in(StateFile());
	std::string line;
	while (std::getline(in, line))
	{
		const size_t tab = line.find('\t');
		if (tab == std::string::npos) continue;
		const std::string kind = line.substr(0, tab);
		const std::string rest = line.substr(tab + 1);
		if (kind == "fav") favorites_.insert(rest);
		else if (kind == "boost")
		{
			const size_t tab2 = rest.find('\t');
			if (tab2 == std::string::npos) continue;
			const int boost = std::atoi(rest.substr(0, tab2).c_str());
			if (boost == 1 || boost == 2) mapBoost_[rest.substr(tab2 + 1)] = boost;
		}
		else if (kind == "crash") dismissedCrash_ = rest;
		else if (kind == "played")
		{
			const size_t tab2 = rest.find('\t');
			if (tab2 == std::string::npos) continue;
			try { lastPlayed_[rest.substr(tab2 + 1)] = std::stoll(rest.substr(0, tab2)); } catch (...) {}
		}
	}
}

void WorkshopMaps::SaveState()
{
	std::error_code ec;
	fs::create_directories(StateFile().parent_path(), ec);
	std::ofstream out(StateFile(), std::ios::trunc);
	if (!out) return;
	for (const std::string& f : favorites_) out << "fav\t" << f << "\n";
	for (const auto& p : mapBoost_) out << "boost\t" << p.second << "\t" << p.first << "\n";
	for (const auto& p : lastPlayed_) out << "played\t" << p.second << "\t" << p.first << "\n";
	if (!dismissedCrash_.empty()) out << "crash\t" << dismissedCrash_ << "\n";
}

void WorkshopMaps::MarkPlayed(const MapEntry& map)
{
	lastPlayed_[map.file.string()] = (long long)std::time(nullptr);
	SaveState();
}

// Crash helper. Rocket League writes down which file it was running when it died. This reads the log from
// the previous session and turns that into plain words, so people know which plugin or map to blame.
// Everything stays on this PC, nothing is sent anywhere.
void WorkshopMaps::CheckLastCrash()
{
	crashLog_.clear();
	PWSTR docs = nullptr;
	if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs)) || !docs) return;
	const fs::path logs = fs::path(docs) / "My Games" / "Rocket League" / "TAGame" / "Logs";
	CoTaskMemFree(docs);

	// The previous session's log is the newest "Launch-backup-..." file.
	std::error_code ec;
	fs::path newest;
	fs::file_time_type newestTime{};
	for (fs::directory_iterator it(logs, ec), end; !ec && it != end; it.increment(ec))
	{
		const std::string name = it->path().filename().string();
		if (!it->is_regular_file(ec) || name.rfind("Launch-backup-", 0) != 0) continue;
		const auto t = it->last_write_time(ec);
		if (newest.empty() || t > newestTime) { newest = it->path(); newestTime = t; }
	}
	if (newest.empty() || newest.filename().string() == dismissedCrash_) return;
	if (fs::file_size(newest, ec) > 64ull * 1024 * 1024) return;

	std::ifstream in(newest, std::ios::binary);
	std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	const size_t fatal = text.find("Fatal error!");
	if (fatal == std::string::npos) return;

	// Walk the list of files in the crash report, top first, until the blank line that ends it.
	std::string firstModule, plugin;
	size_t pos = text.find('\n', fatal);
	while (pos != std::string::npos)
	{
		const size_t lineEnd = text.find('\n', pos + 1);
		const std::string line = text.substr(pos + 1, lineEnd == std::string::npos ? std::string::npos : lineEnd - pos - 1);
		pos = lineEnd;
		const size_t open = line.find("[in ");
		if (open == std::string::npos)
		{
			if (!firstModule.empty()) break;
			continue;
		}
		const size_t close = line.find(']', open);
		const std::string module = Lower(line.substr(open + 4, close == std::string::npos ? std::string::npos : close - open - 4));
		if (firstModule.empty()) firstModule = module;
		if (plugin.empty() && module.find("\\bakkesmod\\plugins\\") != std::string::npos)
			plugin = fs::path(module).stem().string();
	}
	if (firstModule.empty()) return;

	const std::string top = fs::path(firstModule).filename().string();
	if (!plugin.empty())
		crashCulprit_ = "the BakkesMod plugin \"" + plugin + "\"";
	else if (top == "bakkesmod.dll" || top == "pluginsdk.dll")
		crashCulprit_ = "BakkesMod itself, which usually means an out of date plugin";
	else
		crashCulprit_ = "Rocket League itself. That's usually the map: it may not work with the current game, or with the mode it was loaded in";
	crashPlugin_ = plugin;

	// Which map was loaded at the time.
	crashMap_.clear();
	const size_t load = text.rfind("LoadMap: ", fatal);
	if (load != std::string::npos)
	{
		std::string target = text.substr(load + 9, text.find_first_of("?\r\n", load + 9) - load - 9);
		std::replace(target.begin(), target.end(), '\\', '/');
		const std::string stem = fs::path(target).stem().string();
		if (Lower(stem).find("menu_main") == std::string::npos) crashMap_ = PrettyName(stem);
	}
	crashLog_ = newest.filename().string();
}

// Runs once a frame on the game's own thread.
void WorkshopMaps::OnGameTick()
{
	KeepMapBoost();
	WatchResets();
	FixBallRing();
}

// Some maps only work with normal boost (Eversax Olympics needs the boost pads to matter) and some want
// unlimited. The game has one boost setting for all of free play, in Settings > Training. This lets each map
// have its own: the game's setting is left alone, and while that map is up the car's boost is kept the way
// the map was set to in the list. It lets go again as soon as another map loads. Solo play only.
void WorkshopMaps::KeepMapBoost()
{
	if (boostPending_ < 0 && boostNow_ == 0) return;
	const std::string map = Lower(gameWrapper->GetCurrentMap());
	const auto now = std::chrono::steady_clock::now();
	if (boostPending_ >= 0)
	{
		// The map is up once the game reports its name, or failing that any new map a few seconds after asking.
		const bool arrived = !map.empty() && (map == boostExpect_ || (map != boostFrom_ && now - boostPendingAt_ > std::chrono::seconds(3)));
		if (arrived && !gameWrapper->GetLocalCar().IsNull())
		{
			boostNow_ = boostPending_;
			boostMap_ = map;
			boostPending_ = -1;
			cvarManager->log(std::string("Map boost: keeping ") + (boostNow_ == 1 ? "normal" : "unlimited") + " boost on " + map);
		}
		else if (now - boostPendingAt_ > std::chrono::seconds(120))
			boostPending_ = -1;   // the map never came up
	}
	if (boostNow_ == 0) return;
	if (map != boostMap_)
	{
		boostNow_ = 0;   // another map loaded, so the game's own setting is back in charge
		return;
	}
	if (now - boostCheckedAt_ < std::chrono::milliseconds(200)) return;
	boostCheckedAt_ = now;
	if (beaconOn_ || gameWrapper->IsInOnlineGame()) return;   // with other players, the host's rules decide
	CarWrapper car = gameWrapper->GetLocalCar();
	if (car.IsNull()) return;
	BoostWrapper boost = car.GetBoostComponent();
	if (boost.IsNull()) return;
	// The game switches unlimited boost on for each new car, so this is checked again and again, not once.
	if (boostNow_ == 1)
	{
		if (boost.GetUnlimitedBoostRefCount() > 0) boost.SetUnlimitedBoostRefCount(0);
		if (boost.GetRechargeRate() > 0.f) boost.SetRechargeRate2(0.f);   // normal boost comes from pads, not from waiting
	}
	else if (boost.GetUnlimitedBoostRefCount() <= 0)
		boost.SetUnlimitedBoost2(1);
}

// In a hosted game on a map built for one player, one player messing up can send everyone back. Before that
// can be changed, it has to be known what the map does. So while a game hosted from the plugin is running,
// this writes a line to the F6 console (and BakkesMod's log) each time a car is moved somewhere in an
// instant: who, from where, to where. Nothing leaves the PC.
void WorkshopMaps::WatchResets()
{
	if (!beaconOn_)
	{
		if (!watchLast_.empty()) watchLast_.clear();
		return;
	}
	ServerWrapper server = gameWrapper->GetGameEventAsServer();
	if (server.IsNull()) return;
	const auto now = std::chrono::steady_clock::now();
	const float gap = std::chrono::duration<float>(now - watchAt_).count();
	watchAt_ = now;
	ArrayWrapper<CarWrapper> cars = server.GetCars();
	std::map<std::string, Vector> seen;
	for (int i = 0; i < cars.Count() && i < 16; ++i)
	{
		CarWrapper car = cars.Get(i);
		if (car.IsNull()) continue;
		PriWrapper player = car.GetPRI();
		if (player.IsNull()) continue;
		UnrealStringWrapper nameText = player.GetPlayerName();
		const std::string name = nameText.IsNull() ? "player " + std::to_string(i) : nameText.ToString();
		const Vector at = car.GetLocation();
		seen[name] = at;
		const auto before = watchLast_.find(name);
		if (before == watchLast_.end() || gap > 0.25f) continue;   // first look, or the game hitched
		const Vector was = before->second;
		const float moved = std::sqrt((at.X - was.X) * (at.X - was.X) + (at.Y - was.Y) * (at.Y - was.Y) + (at.Z - was.Z) * (at.Z - was.Z));
		// The fastest a car can go is about 2300 a second. Further than that plus a wide margin in one look is a teleport.
		if (moved < 400.f + 3000.f * gap) continue;
		char text[240];
		snprintf(text, sizeof(text), "Reset watch: %s was moved %.0f in one frame, from (%.0f, %.0f, %.0f) to (%.0f, %.0f, %.0f)",
			name.c_str(), moved, was.X, was.Y, was.Z, at.X, at.Y, at.Z);
		cvarManager->log(text);
	}
	watchLast_.swap(seen);
}

// ---- Ball height ring fix ----
//
// On maps where you play on a raised floor, the band inside the game's ring under the ball always looks
// like the ball is at the ceiling. This makes the game draw its own ring correctly, by telling the ring how
// high the ball really is above the floor under it. Because it's the game's real ring, it sits on the floor
// and goes under cars like it should. The memory work is in GameRing.cpp.
//
// It runs offline, when hosting, and in a LAN game you joined. Never in a real online match.
// Idea credit: True Ball Height Indicator by CinderBlock.

// The maps where the game crashed while the fix was on are kept in one small text file, one map per line.
// While the fix is running on a map it also leaves a one-line note. A normal exit removes the note. If the
// note is still there at the next start and the last session crashed, that map goes on the list.
void WorkshopMaps::LoadRingOffMaps()
{
	const fs::path folder = gameWrapper->GetDataFolder() / "workshopmaps";
	std::set<std::string> off;
	{
		std::ifstream in(folder / "ringfix_off.txt");
		std::string line;
		while (std::getline(in, line))
			if (!Trim(line).empty()) off.insert(Lower(Trim(line)));
	}
	std::string running;
	{
		std::ifstream in(folder / "ringfix_running.txt");
		std::getline(in, running);
		running = Lower(Trim(running));
	}
	std::error_code ec;
	fs::remove(folder / "ringfix_running.txt", ec);
	const bool blamed = !running.empty() && !crashLog_.empty() && off.insert(running).second;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		ringOffMaps_ = off;
	}
	if (blamed)
	{
		SaveRingOffMaps();
		SetStatus("The game crashed last time while the ball height ring fix was on, so the fix is now off for that map (" + running + ").", true);
	}
}

void WorkshopMaps::SaveRingOffMaps()
{
	std::set<std::string> off;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		off = ringOffMaps_;
	}
	const fs::path folder = gameWrapper->GetDataFolder() / "workshopmaps";
	std::error_code ec;
	fs::create_directories(folder, ec);
	std::ofstream out(folder / "ringfix_off.txt", std::ios::trunc);
	for (const std::string& map : off) out << map << "\n";
}

void WorkshopMaps::MarkRingRunning()
{
	if (ringRunning_) return;
	ringRunning_ = true;
	const fs::path folder = gameWrapper->GetDataFolder() / "workshopmaps";
	std::error_code ec;
	fs::create_directories(folder, ec);
	std::ofstream out(folder / "ringfix_running.txt", std::ios::trunc);
	out << ringMap_ << "\n";
}

void WorkshopMaps::ClearRingRunning()
{
	if (!ringRunning_) return;
	ringRunning_ = false;
	std::error_code ec;
	fs::remove(gameWrapper->GetDataFolder() / "workshopmaps" / "ringfix_running.txt", ec);
}

// Says what the fix is doing, on the Settings line and once in the F6 console each time it changes.
void WorkshopMaps::RingNote(int stage, const std::string& text)
{
	if (stage == ringStage_) return;
	ringStage_ = stage;
	if (ringLogged_.insert(stage).second) cvarManager->log("Ball ring fix: " + text);
	std::lock_guard<std::mutex> lock(mutex_);
	ringNote_ = text;
}

// Something didn't look right, so the fix stops for the rest of the session and doesn't touch the game again.
void WorkshopMaps::StopRingFix(const std::string& why)
{
	ringStopped_ = true;
	ClearRingRunning();
	RingNote(99, "Turned itself off: " + why + ". It stays off until you switch it back on or restart the game.");
	SetStatus("The ball height ring fix turned itself off: " + why + ".", true);
}

// The old True Ball Height Indicator plugin does the same job. Two plugins changing the same ring is asking
// for trouble, so switch the old one's fix off (its own on/off setting, the plugin itself stays installed).
void WorkshopMaps::TurnOffOldRingPlugin()
{
	CVarWrapper old = cvarManager->getCvar("BallHeight_Enabled");
	if (old.IsNull() || !old.getBoolValue()) return;
	old.setValue(0);
	cvarManager->executeCommand("writeconfig", false);
	SetStatus("Switched off the old True Ball Height Indicator's fix, since the built-in one does the same job.");
}

void WorkshopMaps::FixBallRing()
{
	if (!ringFix_ || ringStopped_) return;

	// A new map: forget what was learned on the last one.
	const std::string map = Lower(gameWrapper->GetCurrentMap());
	if (map != ringMap_)
	{
		ClearRingRunning();   // left the last map in one piece
		ringMap_ = map;
		floorKnown_ = false;
		ringTraceLooked_ = false;
		ringStage_ = -1;
		ringLogged_.clear();
		std::lock_guard<std::mutex> lock(mutex_);
		ringSkipMap_ = ringOffMaps_.count(map) > 0;
		ringNote_.clear();
	}
	if (ringSkipMap_)
	{
		RingNote(1, "Off on this map, because the game crashed here last time with the fix on.");
		return;
	}

	// Offline or hosting, or a LAN game you joined. Anywhere else, leave the game alone.
	ServerWrapper server = gameWrapper->GetGameEventAsServer();
	if (server.IsNull())
	{
		if (!gameWrapper->IsInOnlineGame()) return;
		server = gameWrapper->GetOnlineGame();
		if (server.IsNull()) return;
		GameSettingPlaylistWrapper playlist = server.GetPlaylist();
		if (playlist.IsNull() || !playlist.IsLanMatch()) return;
	}
	BallWrapper ball = server.GetBall();
	if (ball.IsNull()) return;

	// Fallback for the floor height: whatever the car last drove on flat.
	CarWrapper car = gameWrapper->GetLocalCar();
	if (!car.IsNull() && car.IsOnGround() && !car.IsOnWall())
	{
		const Rotator rot = car.GetRotation();
		if (std::abs(rot.Pitch) < 3000 && std::abs(rot.Roll) < 3000)
		{
			floorZ_ = car.GetLocation().Z - 17.f; // a car resting on the floor sits about 17 units up
			floorKnown_ = true;
		}
	}

	// The game's numbers for the names involved. Some only exist once a ball has been loaded, so keep asking
	// (once a second, it's a slow lookup) until they are all there.
	if (!ringNames_.Complete() || ringNames_.trace <= 0)
	{
		const auto now = std::chrono::steady_clock::now();
		if (now - ringNamesAt_ > std::chrono::seconds(1))
		{
			ringNamesAt_ = now;
			const auto look = [this](int& number, const char* name) {
				if (number <= 0) number = gameWrapper->GetFNameIndexByString(name);
			};
			look(ringNames_.groundDecal, "GroundDecal");
			look(ringNames_.altitude, "Altitude");
			look(ringNames_.decalComponent, "DecalComponent");
			look(ringNames_.materialInstanceConstant, "MaterialInstanceConstant");
			look(ringNames_.function, "Function");
			look(ringNames_.setScalarParameterValue, "SetScalarParameterValue");
			look(ringNames_.trace, "Trace");
		}
	}
	if (!ringNames_.Complete())
	{
		RingNote(2, "Waiting for the game to load the ball's ring.");
		return;
	}

	FXActorWrapper effects = ball.GetFXActor();
	if (effects.IsNull())
	{
		RingNote(3, "This ball has no effects, so there's no ring to fix.");
		return;
	}

	const int faultsBefore = gamering::Faults();
	void* material = nullptr;
	gamering::Seen seen;
	const gamering::Find find = gamering::FindRingMaterial((void*)effects.memory_address, ringNames_, material, seen);
	if (find != gamering::Find::Ok)
	{
		if (10 + (int)find != ringStage_)
		{
			// Write down what was there, so a mismatch after a game update can be worked out from the log.
			std::string detail = std::string(gamering::Describe(find)) + ". Effects: " + std::to_string(seen.effects);
			for (int i = 0; i < seen.effects && i < 8; ++i)
				detail += (i ? ", " : " (") + gameWrapper->GetFNameByIndex(seen.names[i]);
			if (seen.effects > 0) detail += ")";
			if (find == gamering::Find::NoEffects)
			{
				detail += ". Memory:";
				for (unsigned int offset = 0x258; offset < 0x2A8; offset += 8)
				{
					unsigned long long value = 0;
					char text[40];
					if (gamering::Peek((void*)effects.memory_address, offset, value)) snprintf(text, sizeof(text), " %x=%llx", offset, value);
					else snprintf(text, sizeof(text), " %x=?", offset);
					detail += text;
				}
			}
			RingNote(10 + (int)find, "Can't fix the ring on this version of the game: " + detail);
		}
		if (gamering::Faults() != faultsBefore) StopRingFix("the game's memory isn't laid out the way it expects");
		return;
	}

	if (!ringSetFn_) ringSetFn_ = gamering::FindFunction(material, ringNames_.setScalarParameterValue, ringNames_);
	if (!ringSetFn_)
	{
		RingNote(20, "Can't fix the ring on this version of the game: the function that changes it wasn't found.");
		if (gamering::Faults() != faultsBefore) StopRingFix("the game's memory isn't laid out the way it expects");
		return;
	}
	if (!ringTraceFn_ && !ringTraceLooked_ && ringNames_.trace > 0)
	{
		ringTraceLooked_ = true;
		ringTraceFn_ = gamering::FindFunction((void*)ball.memory_address, ringNames_.trace, ringNames_);
		cvarManager->log(std::string("Ball ring fix: floor finder ") + (ringTraceFn_ ? (gamering::CanTrace(ringTraceFn_) ? "ready" : "found, but not the one expected") : "not found"));
	}

	// How high is the floor under the ball?
	const Vector at = ball.GetLocation();
	float floorZ = 0.f;
	bool haveFloor = false;
	if (ringTraceFn_ && gamering::CanTrace(ringTraceFn_))
	{
		MarkRingRunning();
		const gamering::Floor floor = gamering::FindFloor((void*)ball.memory_address, ringTraceFn_, at.X, at.Y, at.Z, floorZ);
		if (floor == gamering::Floor::Failed)
		{
			StopRingFix("looking for the floor under the ball went wrong");
			return;
		}
		if (floor == gamering::Floor::Nothing) return;   // nothing under the ball, leave the ring as the game has it
		haveFloor = true;
	}
	else if (floorKnown_)
	{
		floorZ = floorZ_;
		haveFloor = true;
	}
	if (!haveFloor)
	{
		RingNote(30, "Drive on the floor for a second so it can learn the floor's height.");
		return;
	}
	// At normal ground level the game's own ring is already right.
	if (std::fabs(floorZ) < 30.f)
	{
		RingNote(31, "The floor is at normal height here, so there's nothing to fix.");
		return;
	}
	const float altitude = at.Z - floorZ;
	if (altitude <= 0.f) return;

	MarkRingRunning();
	if (!gamering::SetAltitude(material, ringSetFn_, ringNames_, altitude))
	{
		StopRingFix("changing the ring went wrong");
		return;
	}
	if (!ringCallLogged_)
	{
		ringCallLogged_ = true;
		char text[160];
		snprintf(text, sizeof(text), "Ball ring fix: first change sent (ball %.0f above a floor at %.0f). BakkesMod %s it go through.",
			altitude, floorZ, ringCallSeen_ ? "saw" : "did not see");
		cvarManager->log(text);
	}
	if (gamering::Faults() != faultsBefore)
	{
		StopRingFix("the game's memory isn't laid out the way it expects");
		return;
	}
	RingNote(40, std::string("Working on this map (floor found ") + (ringTraceFn_ ? "by looking under the ball" : "from where the car drove") + ").");
}

void WorkshopMaps::SpawnBall()
{
	gameWrapper->Execute([this](GameWrapper* gw) {
		ServerWrapper server = gw->GetGameEventAsServer();
		if (server.IsNull())
		{
			SetStatus("Load a map first. Only the host (or solo play) can spawn a ball.", true);
			return;
		}
		CarWrapper car = gw->GetLocalCar();
		Vector where = car.IsNull() ? Vector(0, 0, 300) : car.GetLocation();
		where.Z += 250;
		server.SpawnBall(where, true, false);
		SetStatus("Ball spawned above your car.");
	});
}

// "by Author   |   Rings, Obstacle course   |   #298"
static std::string CatalogInfoLine(const CatalogEntry& e)
{
	std::string info = e.author.empty() ? "" : "by " + e.author;
	if (!e.tags.empty())
	{
		std::string tags = e.tags;
		ReplaceAll(tags, ",", ", ");
		info += (info.empty() ? "" : "   |   ") + tags;
	}
	info += (info.empty() ? "" : "   |   ") + std::string("#") + std::to_string(e.id);
	return info;
}

// Gets a map's cover picture onto disk in the background: the full picture for the hover box and a small
// copy for the list rows. Fine to call every frame, it does nothing while that picture is being worked on.
void WorkshopMaps::FetchThumb(int id, const std::string& url)
{
	if (id <= 0 || url.rfind(kCdn, 0) != 0) return;   // pictures only ever come from the site's own file host
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (thumbFailed_.count(id) || thumbBusy_.count(id) || thumbBusy_.size() >= 3) return;   // a few at a time
		thumbBusy_.insert(id);
	}
	const fs::path dir = gameWrapper->GetDataFolder() / "workshopmaps" / "thumbs";
	const fs::path file = dir / (std::to_string(id) + ".jpg");
	const fs::path mini = dir / (std::to_string(id) + "_s.jpg");
	std::error_code ec;
	fs::create_directories(dir, ec);

	auto shrink = [this, id, file, mini]() {
		std::error_code ec;
		const bool ok = fs::exists(mini, ec) || MakeSmallPicture(file, mini, 192, 108);
		std::lock_guard<std::mutex> lock(mutex_);
		if (!ok) smallFailed_.insert(id);
		thumbBusy_.erase(id);
	};
	if (fs::exists(file, ec) && fs::file_size(file, ec) > 0)
	{
		// Downloaded by an older version that only kept the full picture.
		BeginJob();
		std::thread([shrink]() {
			JobDone done;
			shrink();
		}).detach();
		return;
	}

	fs::path part = file;
	part += ".part";
	CurlRequest req;
	req.url = url;
	req.verb = "GET";
	req.headers["User-Agent"] = kUserAgent;
	BeginJob();
	HttpWrapper::SendCurlRequest(req, part.wstring(), [this, id, file, part, shrink](int code, std::wstring) {
		JobDone done;
		std::error_code ec;
		const auto size = fs::exists(part, ec) ? fs::file_size(part, ec) : 0;
		bool ok = code == 200 && size > 0 && size < 8 * 1024 * 1024;
		if (ok)
		{
			fs::rename(part, file, ec);
			ok = !ec;
		}
		if (ok)
		{
			shrink();
			return;
		}
		fs::remove(part, ec);
		std::lock_guard<std::mutex> lock(mutex_);
		thumbFailed_.insert(id);
		thumbBusy_.erase(id);
	});
}

// Returns a map's full cover picture once it's ready to draw, or nothing while it's still on its way.
// Pictures are kept on disk after the first download.
std::shared_ptr<ImageWrapper> WorkshopMaps::GetThumb(int id, const std::string& url, bool mayDownload)
{
	if (id <= 0 || url.empty()) return nullptr;
	if (auto it = thumbs_.find(id); it != thumbs_.end()) return it->second;
	if (!mayDownload) return nullptr;
	{
		// A picture that couldn't be read and shrunk isn't shown full size either.
		std::lock_guard<std::mutex> lock(mutex_);
		if (smallFailed_.count(id)) return nullptr;
	}

	const fs::path file = gameWrapper->GetDataFolder() / "workshopmaps" / "thumbs" / (std::to_string(id) + ".jpg");
	std::error_code ec;
	if (fs::exists(file, ec) && fs::file_size(file, ec) > 0)
	{
		// Full pictures can be big, so only a handful stay loaded at once.
		while (thumbOrder_.size() >= 6)
		{
			if (auto old = thumbs_.find(thumbOrder_.front()); old != thumbs_.end())
			{
				retiredThumbs_.push_back(old->second);
				thumbs_.erase(old);
			}
			thumbOrder_.erase(thumbOrder_.begin());
		}
		auto image = std::make_shared<ImageWrapper>(file.wstring(), false, true);
		thumbs_[id] = image;
		thumbOrder_.push_back(id);
		return image;
	}
	FetchThumb(id, url);
	return nullptr;
}

// Returns the small copy of a map's cover picture for a list row, or nothing while it's still on its way.
std::shared_ptr<ImageWrapper> WorkshopMaps::GetSmallThumb(int id, const std::string& url)
{
	if (id <= 0 || url.empty()) return nullptr;
	if (auto it = smallThumbs_.find(id); it != smallThumbs_.end()) return it->second;

	// Not loaded yet: look for it a few times a second, not every frame.
	const double now = ImGui::GetTime();
	double& next = thumbCheckAt_[id];
	if (now < next) return nullptr;
	next = now + 0.3;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (thumbFailed_.count(id) || smallFailed_.count(id))
		{
			next = now + 3600.0;
			return nullptr;
		}
		if (thumbBusy_.count(id)) return nullptr;
	}

	const fs::path mini = gameWrapper->GetDataFolder() / "workshopmaps" / "thumbs" / (std::to_string(id) + "_s.jpg");
	std::error_code ec;
	if (fs::exists(mini, ec) && fs::file_size(mini, ec) > 0)
	{
		// These are tiny, so hundreds can stay loaded. The cap only matters if the list grows a lot.
		while (smallOrder_.size() >= 600)
		{
			if (auto old = smallThumbs_.find(smallOrder_.front()); old != smallThumbs_.end())
			{
				retiredThumbs_.push_back(old->second);
				smallThumbs_.erase(old);
			}
			smallOrder_.erase(smallOrder_.begin());
		}
		auto image = std::make_shared<ImageWrapper>(mini.wstring(), false, true);
		smallThumbs_[id] = image;
		smallOrder_.push_back(id);
		return image;
	}
	FetchThumb(id, url);
	return nullptr;
}

// The small picture at the start of a list row. Rows without a picture get an empty box the same size, so
// everything still lines up. Returns true while the mouse is on it.
bool WorkshopMaps::DrawRowThumb(int id, const std::string& url, float height)
{
	const ImVec2 size(std::floor(height * 16.f / 9.f), height);
	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	const ImVec2 p1(p0.x + size.x, p0.y + size.y);
	void* texture = nullptr;
	if (id > 0 && !url.empty() && ImGui::IsRectVisible(size))   // rows scrolled out of view don't load anything
	{
		std::shared_ptr<ImageWrapper> picture = GetSmallThumb(id, url);
		if (picture && picture->IsLoadedForImGui()) texture = picture->GetImGuiTex();
	}
	ImGui::Dummy(size);
	const bool hovered = ImGui::IsItemHovered();
	ImDrawList* draw = ImGui::GetWindowDrawList();
	if (texture)
		draw->AddImageRounded((ImTextureID)texture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 3.f);
	else
		draw->AddRectFilled(p0, p1, IM_COL32(255, 255, 255, 14), 3.f);
	return hovered;
}

// Inside a hover box: a map's full picture, or a note while it's on its way.
void WorkshopMaps::DrawBigPicture(int id, const std::string& url, bool settled)
{
	if (url.empty()) return;
	std::shared_ptr<ImageWrapper> picture = GetThumb(id, url, settled);
	if (picture && picture->IsLoadedForImGui())
	{
		const Vector2F size = picture->GetSizeF();
		if (void* texture = size.X > 1.f && size.Y > 1.f ? picture->GetImGuiTex() : nullptr)
		{
			float w = 380.f, h = w * size.Y / size.X;
			if (h > 240.f) { h = 240.f; w = h * size.X / size.Y; }
			ImGui::Image((ImTextureID)texture, ImVec2(w, h));
			return;
		}
	}
	bool failed = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		failed = thumbFailed_.count(id) > 0;
	}
	if (!failed) ImGui::TextDisabled("Loading picture...");
}

// Browse tab: every map from bakkesplugins.com in one searchable list, with one-click install.
void WorkshopMaps::RenderBrowseTab(const std::vector<MapEntry>& maps, bool busy)
{
	LoadCatalog(false);

	// Pull in a new list when one has arrived, and rebuild the map type choices.
	const int version = catalogVersion_;
	if (version != catalogSeen_)
	{
		{
			std::lock_guard<std::mutex> lock(mutex_);
			catalogView_ = catalog_;
		}
		catalogSeen_ = version;
		catalogSortSeen_ = -1;
		std::map<std::string, int> counts;
		for (const CatalogEntry& e : catalogView_)
		{
			size_t a = 0;
			while (a < e.tags.size())
			{
				size_t b = e.tags.find(',', a);
				if (b == std::string::npos) b = e.tags.size();
				if (b > a) ++counts[e.tags.substr(a, b - a)];
				a = b + 1;
			}
		}
		catalogTags_.assign(counts.begin(), counts.end());
		std::sort(catalogTags_.begin(), catalogTags_.end(), [](const auto& x, const auto& y) { return x.second > y.second; });
		if (!browseTag_.empty() && browseTag_ != "-" && counts.count(browseTag_) == 0) browseTag_.clear();
	}
	if (browseSort_ != catalogSortSeen_)
	{
		const int mode = browseSort_;
		std::stable_sort(catalogView_.begin(), catalogView_.end(), [mode](const CatalogEntry& a, const CatalogEntry& b) {
			if (mode == 1) return a.updated > b.updated;
			if (mode == 2) return Lower(a.name) < Lower(b.name);
			return a.downloads > b.downloads;
		});
		catalogSortSeen_ = browseSort_;
	}

	const int state = catalogState_;
	if (catalogView_.empty())
	{
		ImGui::Spacing();
		if (state == 3)
		{
			ImGui::TextColored(kWarn, "Couldn't load the map list. Check your internet and try again.");
			if (PrimaryButton("Try again")) LoadCatalog(true);
			ImGui::SameLine();
		}
		else
			ImGui::TextDisabled("Loading the map list...");
		if (ImGui::Button("Open bakkesplugins.com instead"))
			ShellExecuteA(nullptr, "open", kSite, nullptr, nullptr, SW_SHOWNORMAL);
		return;
	}

	// ---- Search, type, sort ----
	ImGui::Spacing();
	ImGui::PushItemWidth(200);
	ImGui::InputTextWithHint("##browsefilter", "Search maps or creators", &browseFilter_);
	ImGui::PopItemWidth();
	ImGui::SameLine();
	ImGui::PushItemWidth(140);
	// "-" stands for maps whose page doesn't list a type.
	int untyped = 0;
	for (const CatalogEntry& e : catalogView_) if (e.tags.empty()) ++untyped;
	const std::string untypedLabel = "Everything else  (" + std::to_string(untyped) + ")";
	const char* tagPreview = browseTag_.empty() ? "All maps" : browseTag_ == "-" ? "Everything else" : browseTag_.c_str();
	if (ImGui::BeginCombo("##browsetag", tagPreview))
	{
		if (ImGui::Selectable("All maps", browseTag_.empty())) browseTag_.clear();
		for (const auto& tag : catalogTags_)
		{
			const std::string label = tag.first + "  (" + std::to_string(tag.second) + ")";
			if (ImGui::Selectable(label.c_str(), browseTag_ == tag.first)) browseTag_ = tag.first;
		}
		if (untyped > 0 && ImGui::Selectable(untypedLabel.c_str(), browseTag_ == "-")) browseTag_ = "-";
		ImGui::EndCombo();
	}
	ImGui::PopItemWidth();
	ImGui::SameLine();
	ImGui::PushItemWidth(150);
	const char* sorts[] = { "Most downloaded", "Newest", "Name A to Z" };
	ImGui::Combo("##browsesort", &browseSort_, sorts, IM_ARRAYSIZE(sorts));
	ImGui::PopItemWidth();
	ImGui::SameLine();
	if (state == 1) ImGui::TextDisabled("Checking...");
	else if (ImGui::Button("Refresh list")) LoadCatalog(true);

	if (busy) ImGui::ProgressBar(progress_.load(), ImVec2(-1, 0));

	// What's already installed, by map number and by name.
	std::map<std::string, const MapEntry*> byId, byName;
	for (const MapEntry& m : maps)
	{
		if (!m.id.empty()) byId[m.id] = &m;
		byName[NameKey(m.name)] = &m;
	}

	const std::string filter = Lower(Trim(browseFilter_));
	const bool wantUntyped = browseTag_ == "-";
	const std::string wantedTag = browseTag_.empty() || wantUntyped ? "" : "," + browseTag_ + ",";
	int shown = 0;
	bool anyHovered = false;
	const float listHeight = (std::max)(180.f, ImGui::GetContentRegionAvail().y - 95.f);
	ImGui::BeginChild("##browse", ImVec2(0, listHeight), true);
	const float rightEdge = ImGui::GetWindowContentRegionWidth();
	const float rowThumbH = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y + ImGui::GetTextLineHeight();
	for (const CatalogEntry& e : catalogView_)
	{
		if (!filter.empty() && e.search.find(filter) == std::string::npos) continue;
		if (wantUntyped && !e.tags.empty()) continue;
		if (!wantedTag.empty() && ("," + e.tags + ",").find(wantedTag) == std::string::npos) continue;
		++shown;
		ImGui::PushID(e.id);

		const MapEntry* installed = nullptr;
		if (auto it = byId.find(std::to_string(e.id)); it != byId.end()) installed = it->second;
		else if (auto it2 = byName.find(NameKey(e.name)); it2 != byName.end()) installed = it2->second;

		// Small picture down the left side, with the two lines of text next to it.
		const bool thumbHovered = DrawRowThumb(e.id, e.image, rowThumbH);
		ImGui::SameLine();
		const float textX = ImGui::GetCursorPosX();
		ImGui::BeginGroup();

		const bool isTextures = e.id == kTexturesMapId;
		if (isTextures) installed = nullptr;
		if (isTextures)
		{
			if (texturesMissing_ == 0) ImGui::TextColored(kGood, "Installed");
			else if (texturesBusy_ || textureDownload_) ImGui::TextDisabled("Working...");
			else if (PrimaryButton("Install")) DownloadTextures();
		}
		else if (installed)
		{
			if (ImGui::Button("Play")) LoadMap(*installed);
		}
		else if (busy)
		{
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.64f, 1.f));
			ImGui::Button("Wait...");
			ImGui::PopStyleColor();
		}
		else if (PrimaryButton("Install"))
			InstallFromInput(std::to_string(e.id));

		ImGui::SameLine();
		ImGui::TextUnformatted(e.name.c_str());
		const bool nameHovered = ImGui::IsItemHovered();
		if (installed)
		{
			ImGui::SameLine();
			ImGui::TextColored(kGood, "Installed");
		}
		const std::string count = ShortCount(e.downloads) + " downloads";
		ImGui::SameLine(rightEdge - textX - ImGui::CalcTextSize(count.c_str()).x - 4.f);   // positions inside a group count from where the group starts
		ImGui::TextDisabled("%s", count.c_str());

		// Second line: who made it, what kind of map it is, and the map number.
		ImGui::TextDisabled("%s", CatalogInfoLine(e).c_str());
		const bool infoHovered = ImGui::IsItemHovered();
		ImGui::EndGroup();

		if (nameHovered || infoHovered || thumbHovered)
		{
			anyHovered = true;
			if (hoverId_ != e.id)
			{
				hoverId_ = e.id;
				hoverSince_ = ImGui::GetTime();
			}
			// Wait a beat before fetching the full picture, so sweeping the mouse down the list doesn't download them all.
			const bool settled = ImGui::GetTime() - hoverSince_ > 0.25;
			if (!e.description.empty() || !e.image.empty())
			{
				ImGui::BeginTooltip();
				DrawBigPicture(e.id, e.image, settled);
				ImGui::PushTextWrapPos(380.f);
				if (!e.description.empty()) ImGui::TextUnformatted(e.description.c_str());
				if (!e.updated.empty()) ImGui::TextDisabled("Updated %s", e.updated.c_str());
				ImGui::PopTextWrapPos();
				ImGui::EndTooltip();
			}
		}
		ImGui::Separator();
		ImGui::PopID();
	}
	if (!anyHovered) hoverId_ = 0;
	if (shown == 0) ImGui::TextWrapped("Nothing matches that. Try a shorter search or pick All maps.");
	ImGui::EndChild();

	ImGui::TextDisabled("%d of %d maps. Hover a map for a bigger picture and its description.", shown, (int)catalogView_.size());
	ImGui::SameLine(ImGui::GetWindowContentRegionWidth() - 150);
	if (ImGui::SmallButton("Open the website"))
		ShellExecuteA(nullptr, "open", kSite, nullptr, nullptr, SW_SHOWNORMAL);
}

// The room server list. A built-in server works out of the box, this swaps in the current list from GitHub.
void WorkshopMaps::LoadRelays()
{
	if (relaysAsked_) return;
	relaysAsked_ = true;
	CurlRequest req;
	req.url = kRelaysUrl;
	req.verb = "GET";
	BeginJob();
	HttpWrapper::SendCurlRequest(req, [this](int code, std::string data) {
		JobDone done;
		if (code != 200 || data.size() > 8000) return;
		// One server per line: name, address, port, separated by tabs. Lines starting with # are notes.
		std::vector<RelayServer> list;
		std::string line;
		data += "\n";
		for (char ch : data)
		{
			if (ch != '\n') { if (ch != '\r') line += ch; continue; }
			std::vector<std::string> cols;
			std::string piece;
			for (char c : line)
			{
				if (c == '\t') { cols.push_back(piece); piece.clear(); }
				else piece += c;
			}
			cols.push_back(piece);
			const bool note = line.empty() || line[0] == '#';
			line.clear();
			if (note || cols.size() < 3 || list.size() >= 12) continue;
			RelayServer server;
			for (unsigned char c : cols[0]) if (c >= 32 && c < 127 && server.name.size() < 24) server.name += (char)c;
			server.ip = Trim(cols[1]);
			const std::string port = Trim(cols[2]);
			in_addr parsed{};
			if (server.ip.size() > 15 || inet_pton(AF_INET, server.ip.c_str(), &parsed) != 1) continue;
			if (port.empty() || port.size() > 5 || !std::all_of(port.begin(), port.end(), [](unsigned char c) { return std::isdigit(c); })) continue;
			server.port = std::stoi(port);
			if (server.port < 1 || server.port > 65535) continue;
			list.push_back(server);
		}
		if (list.empty()) return;
		std::lock_guard<std::mutex> lock(mutex_);
		relays_ = std::move(list);
	});
}

// Opens a room for the map that's being hosted. Friends then get in with a short code, through the room
// server, with no Radmin and no router setup on anyone's side.
void WorkshopMaps::StartRoom(const MapEntry& map)
{
	std::vector<RelayServer> relays;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		relays = relays_;
	}
	const int players = std::clamp(hostPlayers_, 2, 8) & ~1;
	const bool isPublic = roomPublic_;
	roomIsPublic_ = isPublic;
	const std::string mapId = map.id, mapName = map.name;
	// The map file's size goes along, so a friend's plugin can tell when their copy is a different version.
	// A .udk is renamed to .upk when it's hosted, which is why the size is looked up both ways.
	std::error_code ec;
	fs::path upk = map.file;
	upk.replace_extension(".upk");
	auto size = fs::file_size(map.file, ec);
	if (ec) { ec.clear(); size = fs::file_size(upk, ec); }
	const long long mapBytes = ec ? 0 : (long long)size;
	gameWrapper->Execute([this, relays, players, isPublic, mapId, mapName, mapBytes](GameWrapper*) {
		UnrealStringWrapper playerName = gameWrapper->GetPlayerName();
		const std::string hostName = playerName.IsNull() ? std::string("Someone") : playerName.ToString();
		room_.Start(relays, isPublic, players, mapId, hostName, mapName, kPort, mapBytes);
	});
}

// Looks a room code up on the room servers. When one of them knows it, the UI thread connects on its next frame.
// `only` narrows the search to one server: a room picked off the public list is asked for on the server that
// listed it, since two servers could each have a room with the same code.
void WorkshopMaps::JoinRoom(const std::string& code, std::vector<RelayServer> only)
{
	if (roomJoinState_.exchange(1) == 1) return;
	std::vector<RelayServer> relays = std::move(only);
	if (relays.empty())
	{
		std::lock_guard<std::mutex> lock(mutex_);
		relays = relays_;
	}
	BeginJob();
	std::thread([this, relays, code]() {
		JobDone done;
		const RoomTicket ticket = RoomLookup(relays, code);
		{
			std::lock_guard<std::mutex> lock(mutex_);
			if (ticket.ok)
			{
				pendingJoin_ = ticket.address + (ticket.mapId.empty() ? "" : "/" + ticket.mapId);
				pendingJoinRoom_ = code;
				pendingJoinBytes_ = ticket.mapBytes;
			}
			roomJoinError_ = ticket.ok ? std::string() : ticket.error;
		}
		roomJoinState_ = ticket.ok ? 0 : 2;
	}).detach();
}

void WorkshopMaps::RefreshPublicRooms()
{
	if (roomListState_.exchange(1) == 1) return;
	std::vector<RelayServer> relays;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		relays = relays_;
	}
	BeginJob();
	std::thread([this, relays]() {
		JobDone done;
		bool reached = false;
		std::vector<PublicRoom> rooms = RoomList(relays, reached);
		{
			std::lock_guard<std::mutex> lock(mutex_);
			publicRooms_ = std::move(rooms);
		}
		roomListState_ = reached ? 2 : 3;
	}).detach();
}

// The map picked for hosting is remembered by its file, not by its place in the list. Hosting a map moves it
// up the "recently played" order, and a remembered row number would then point at some other map.
void WorkshopMaps::ResolveHostMap(const std::vector<MapEntry>& maps)
{
	for (int i = 0; i < (int)maps.size(); ++i)
		if (maps[i].file.string() == hostMapFile_) { hostMap_ = i; return; }
	if (hostMap_ < 0 || hostMap_ >= (int)maps.size()) hostMap_ = 0;
	if (!maps.empty()) hostMapFile_ = maps[hostMap_].file.string();
}

// Hosting screen: the map, mode and player count.
void WorkshopMaps::RenderHostMapPicker(const std::vector<MapEntry>& maps)
{
	ImGui::PushItemWidth(300);
	// Typing here narrows the list and jumps straight to the first map that fits.
	const bool typed = ImGui::InputTextWithHint("##hostsearch", "Search your maps", &hostFilter_);
	const std::string hostFilter = Lower(Trim(hostFilter_));
	if (typed && !hostFilter.empty())
		for (int i = 0; i < (int)maps.size(); ++i)
			if (Lower(maps[i].name).find(hostFilter) != std::string::npos) { hostMap_ = i; break; }
	if (ImGui::BeginCombo("Map", maps[hostMap_].name.c_str()))
	{
		int listed = 0;
		for (int i = 0; i < (int)maps.size(); ++i)
		{
			if (!hostFilter.empty() && Lower(maps[i].name).find(hostFilter) == std::string::npos) continue;
			++listed;
			ImGui::PushID(i);
			if (ImGui::Selectable(maps[i].name.c_str(), i == hostMap_)) hostMap_ = i;
			ImGui::PopID();
		}
		if (listed == 0) ImGui::TextDisabled("No map matches that search.");
		ImGui::EndCombo();
	}
	if (ToggleButton("Free roam", hostFreeRoam_)) hostFreeRoam_ = !hostFreeRoam_;
	ImGui::SameLine();
	ImGui::TextDisabled("For rings and obstacle maps with friends.");
	if (hostFreeRoam_)
	{
		ImGui::TextWrapped("Game mode: Free roam. No clock, unlimited boost for everyone, and a goal doesn't stop play. "
			"It still opens with one kickoff countdown, because the game only lets other players into a match.");
		if (ToggleButton("Online Free Play rules", hostOnlineFreeplay_)) hostOnlineFreeplay_ = !hostOnlineFreeplay_;
		ImGui::SameLine();
		ImGui::TextDisabled("Experimental. Starts the game the way Rocket League's own Online Free Play does.");
		if (hostOnlineFreeplay_)
			ImGui::TextWrapped("Untested with a home-hosted game. If it acts up or friends can't get in, turn this off and host again.");
	}
	else
		ImGui::Combo("Game mode", &hostMode_, kModeNames, IM_ARRAYSIZE(kModeNames));
	ImGui::SliderInt("Max players", &hostPlayers_, 2, 8);
	ImGui::PopItemWidth();
	hostMapFile_ = maps[hostMap_].file.string();
}

// Hosting screen: the heads up for maps a friend's plugin can't download by itself.
void WorkshopMaps::RenderHostMapWarning(const std::vector<MapEntry>& maps, bool busy)
{
	if (maps[hostMap_].id.empty())
	{
		std::string matched;
		const int matchedId = MatchCatalog(maps[hostMap_].name, matched);
		ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
		if (matchedId > 0)
			ImGui::TextWrapped("Heads up: this map wasn't installed through the plugin, so your friends' plugin can't download it for them. "
				"Reinstall it through the plugin once and it downloads for them automatically from then on.");
		else
			ImGui::TextWrapped("Heads up: this map wasn't installed through the plugin and it isn't on bakkesplugins under this name, "
				"so your friends' plugin can't download it for them. They need the same map file from you first.");
		ImGui::PopStyleColor();
		if (matchedId > 0)
		{
			if (!reinstallQueue_.empty() || busy) ImGui::TextDisabled("Reinstalling...");
			else if (PrimaryButton("Reinstall it through the plugin")) QueueReinstall(std::to_string(matchedId), maps[hostMap_].file);
			ImGui::SameLine();
			ImGui::TextDisabled("Matched to: %s", matched.c_str());
		}
	}
}

void WorkshopMaps::RenderHostPasswordHelp()
{
	if (ImGui::TreeNode("Friends get \"Password does not match\"?"))
	{
		ImGui::TextWrapped("Good news first: that means they reached you. Rocket League is reusing a password from an old private match of yours. Clear it once:");
		ImGui::BulletText("Leave this game and go to Play, then Custom Games.");
		ImGui::BulletText("Start creating a private or local match and empty the Password box.");
		ImGui::BulletText("Create the match, then leave it.");
		ImGui::BulletText("Come back here and host again.");
		ImGui::TextWrapped("Or skip all that and just tell your friends the old password. They can type it on their joining screen.");
		ImGui::TreePop();
	}
}

void WorkshopMaps::RenderJoinPasswordHelp()
{
	SectionTitle("GOT \"PASSWORD DOES NOT MATCH\"?");
	ImGui::TextWrapped("That means you reached the host, so the hard part works. The host's game still has a password saved from an old private match. "
		"Two ways to fix it:");
	ImGui::BulletText("Best: the host clears it once (the steps are on their hosting screen).");
	ImGui::BulletText("Or the host tells you that old password and you type it here, then Join again:");
	ImGui::PushItemWidth(200);
	if (ImGui::InputTextWithHint("##joinpw", "Host's old password", &joinPassword_)) joinPasswordFor_.clear();   // typed fresh, so it goes with the next host joined
	ImGui::PopItemWidth();
	ImGui::TextDisabled("Only sent to the host you join next. Letters and numbers work best.");
}

// Joining with a room code: type it, or pick a room off the public list.
void WorkshopMaps::RenderRoomJoin(bool busy)
{
	SectionTitle("TYPE THE ROOM CODE THE HOST GAVE YOU");
	ImGui::PushItemWidth(140);
	const bool enter = ImGui::InputTextWithHint("##roomcode", "Like 48213", &roomCodeBuf_,
		ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsDecimal);
	ImGui::PopItemWidth();
	ImGui::SameLine();
	const int joining = roomJoinState_;
	if (joining == 1) ImGui::TextDisabled("Looking for the room...");
	else if (PrimaryButton("Join") || enter) JoinRoom(roomCodeBuf_);
	if (joining == 2)
	{
		std::string error;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			error = roomJoinError_;
		}
		ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
		ImGui::TextWrapped("%s", error.c_str());
		ImGui::PopStyleColor();
	}
	if (busy) ImGui::ProgressBar(progress_.load(), ImVec2(-1, 0));
	ImGui::TextWrapped("Wait until the host is in the map, then hit Join. If you don't have the map, the plugin installs it first, then you hit Join again. "
		"Nothing else to install and no router setup.");

	SectionTitle("OR PICK A PUBLIC ROOM");
	const int listing = roomListState_;
	if (listing == 1) ImGui::TextDisabled("Looking for rooms...");
	else if (ImGui::Button(listing == 0 ? "Show public rooms" : "Refresh")) RefreshPublicRooms();
	if (listing == 3) ImGui::TextWrapped("Couldn't reach the room server. Check your internet and try again.");
	if (listing == 2)
	{
		std::vector<PublicRoom> rooms;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			rooms = publicRooms_;
		}
		if (rooms.empty()) ImGui::TextDisabled("No public rooms are open right now.");
		for (int i = 0; i < (int)rooms.size(); ++i)
		{
			const PublicRoom& room = rooms[i];
			ImGui::PushID(4000 + i);
			if (room.players >= room.maxPlayers && room.maxPlayers > 0) ImGui::TextDisabled("Full");
			else if (PrimaryButton("Join") && joining != 1)
			{
				roomCodeBuf_ = room.code;
				JoinRoom(room.code, { room.relay });
			}
			ImGui::SameLine();
			ImGui::Text("%s is hosting %s", room.hostName.empty() ? "Someone" : room.hostName.c_str(),
				room.mapName.empty() ? "a workshop map" : room.mapName.c_str());
			ImGui::SameLine();
			ImGui::TextDisabled("%d/%d  |  %s", room.players, room.maxPlayers, room.region.c_str());
			ImGui::PopID();
		}
	}

	RenderJoinPasswordHelp();
}

// Hosting with a room code: pick the map, hit one button, read the code out to your friends.
void WorkshopMaps::RenderRoomHost(const std::vector<MapEntry>& maps, bool busy)
{
	if (maps.empty())
	{
		ImGui::TextDisabled("Install a map on the Workshop Maps or Browse tab first.");
		return;
	}
	ResolveHostMap(maps);
	const int state = room_.GetState();

	if (state == RoomHost::Open)
	{
		const std::string code = room_.Code();
		SectionTitle("YOUR ROOM IS OPEN");
		ImGui::TextUnformatted("Room code:");
		ImGui::SetWindowFontScale(2.4f);
		ImGui::TextColored(kAccent, "%s", code.c_str());
		ImGui::SetWindowFontScale(1.f);
		if (PrimaryButton("Copy code"))
		{
			ImGui::SetClipboardText(code.c_str());
			SetStatus("Room code copied. Send it to your friends.");
		}
		ImGui::SameLine();
		if (ImGui::Button("Copy invite"))
		{
			const std::string invite =
				"Join my Rocket League workshop map!\n"
				"1. Get the Workshop Maps 2.0 plugin: " + std::string(kPluginDownloadUrl) + "\n"
				"   Drop it in your BakkesMod plugins folder (BakkesMod > File > Open BakkesMod folder > plugins).\n"
				"2. Launch Rocket League with anti-cheat off, press F6 and type: plugin load workshopmaps2\n"
				"3. F2 > Plugins > Workshop Maps 2.0 > Open, go to Play with Friends, pick \"I'm joining\", type this room code and hit Join:\n"
				+ code;
			ImGui::SetClipboardText(invite.c_str());
			SetStatus("Invite copied. Paste it to your friend.");
		}
		const int players = room_.Players();
		if (players <= 1) ImGui::TextUnformatted("Just you so far.");
		else ImGui::Text("%d players in the room, counting you.", players);
		ImGui::TextDisabled("%s server  |  %s", room_.Region().c_str(), roomIsPublic_ ? "public room, anyone can see it in the room list" : "not listed, only people with the code get in");
		ImGui::TextWrapped("Send the code to your friends. They open this tab, pick \"I'm joining\", type it and hit Join. "
			"\"Copy invite\" is the code plus setup steps, for friends who don't have the plugin yet.");
		ImGui::Spacing();
		if (ImGui::Button("Close room")) room_.RequestStop();
		ImGui::SameLine();
		ImGui::TextDisabled("Friends in the game get dropped. Leaving the map closes it too.");
		ImGui::TextWrapped("The game runs on your PC, so it ends for everyone when you leave or close Rocket League.");
		RenderHostMapWarning(maps, busy);
		RenderHostPasswordHelp();
		return;
	}

	SectionTitle("STEP 1: PICK THE MAP");
	RenderHostMapPicker(maps);
	if (ToggleButton("Public room", roomPublic_)) roomPublic_ = !roomPublic_;
	ImGui::SameLine();
	ImGui::TextDisabled(roomPublic_ ? "Anyone with the plugin can see it in the room list and join." : "Not listed. Only people you give the code to can join.");
	RenderHostMapWarning(maps, busy);

	SectionTitle("STEP 2: OPEN THE ROOM");
	if (state == RoomHost::Opening)
	{
		ImGui::TextDisabled("Getting a room code...");
		return;
	}
	if (state == RoomHost::Failed)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
		ImGui::TextWrapped("%s", room_.Error().c_str());
		ImGui::PopStyleColor();
	}
	const int matchReady = MatchReadyState(maps[hostMap_].file);
	bool go = false;
	if (matchReady == 0)
		ImGui::TextDisabled("Checking if this map can be hosted...");
	else if (matchReady == 2)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
		ImGui::TextWrapped("This map isn't built for matches. It has no kickoff spot for the game to use, "
			"and hosting it will probably crash Rocket League. Pick a different map to play with friends.");
		ImGui::PopStyleColor();
		go = ImGui::Button("Host anyway");
	}
	else
		go = PrimaryButton("Host with a room code");
	if (go)
	{
		HostGame(maps[hostMap_]);
		StartRoom(maps[hostMap_]);
		SetStatus("Hosting " + maps[hostMap_].name + ". Your room code shows up here in a moment.");
	}
	ImGui::TextWrapped("This loads the map and gives you a 5 digit code. Your friends type it on their \"I'm joining\" screen and they're in. "
		"Nobody installs Radmin and nobody touches a router.");
	RenderHostPasswordHelp();
}

void WorkshopMaps::RenderFriendsTab(const std::vector<MapEntry>& maps, bool busy)
{
	ImGui::TextWrapped("One person hosts and everyone else joins. Everybody needs this plugin and has to launch Rocket League with anti-cheat off.");
	ImGui::Spacing();

	// Pick a side first, so only the steps for that side show.
	ImGui::TextUnformatted("What are you doing?");
	ImGui::SameLine();
	if (friendsRole_ == 0 ? PrimaryButton("I'm hosting") : ImGui::Button("I'm hosting")) friendsRole_ = 0;
	ImGui::SameLine();
	if (friendsRole_ == 1 ? PrimaryButton("I'm joining") : ImGui::Button("I'm joining")) friendsRole_ = 1;
	ImGui::TextUnformatted("How?");
	ImGui::SameLine();
	if (friendsWay_ == 0 ? PrimaryButton("Room code (easiest)") : ImGui::Button("Room code (easiest)")) friendsWay_ = 0;
	ImGui::SameLine();
	if (friendsWay_ == 1 ? PrimaryButton("Radmin, same house or router") : ImGui::Button("Radmin, same house or router")) friendsWay_ = 1;
	ImGui::Separator();

	// A room code was looked up and found: connect to it.
	LoadRelays();
	{
		std::string found, foundRoom;
		long long foundBytes = 0;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			found.swap(pendingJoin_);
			foundRoom.swap(pendingJoinRoom_);
			foundBytes = pendingJoinBytes_;
			pendingJoinBytes_ = 0;
		}
		if (!found.empty()) JoinGame(found, foundRoom, foundBytes);
	}
	// A join that stopped to install the map: carry on with it now the install is over.
	if (!resumeJoin_.empty() && !busy)
	{
		std::string join, room;
		join.swap(resumeJoin_);
		room.swap(resumeRoom_);
		bool have = false;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			for (const MapEntry& m : maps_) if (m.id == resumeMapId_) have = true;
		}
		// Not installed means the install failed, and its message is already on screen. Too long ago means
		// the player has moved on, and joining out of nowhere would be a surprise.
		if (have && ImGui::GetTime() - resumeSince_ < 15 * 60.0)
		{
			if (!room.empty()) JoinRoom(room);   // a room is looked up again, the first lookup has run out by now
			else JoinGame(join);
		}
	}
	if (friendsWay_ == 0)
	{
		if (friendsRole_ == 1) RenderRoomJoin(busy);
		else RenderRoomHost(maps, busy);
		return;
	}

	std::vector<std::pair<std::string, std::string>> vlans;
	std::string ip, localIp;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		vlans = vlans_;
		localIp = localIp_;
		// Pick an address without being asked: a virtual LAN one if there is one, since friends anywhere can
		// reach it, otherwise the home network one.
		if (Trim(shareIp_).empty()) shareIp_ = !vlans.empty() ? vlans[0].second : localIp;
		ip = shareIp_;
	}

	// ================= Joining =================
	if (friendsRole_ == 1)
	{
		// One-button way first: works in the same house, and over Radmin too.
		SectionTitle("EASY WAY: FIND THE GAME");
		const int finding = findState_;
		if (finding == 1) ImGui::TextDisabled("Looking for games...");
		else if (PrimaryButton("Find games on my network")) FindLocalGames();
		ImGui::SameLine();
		ImGui::TextDisabled("The host has to be in the map already.");
		if (finding == 2)
		{
			std::vector<FoundGame> games;
			{
				std::lock_guard<std::mutex> lock(mutex_);
				games = foundGames_;
			}
			if (games.empty())
				ImGui::TextWrapped("No games found. Make sure the host hit \"Host this map\" and is in the map, then try again. If it still finds nothing, use the code steps below.");
			for (int i = 0; i < (int)games.size(); ++i)
			{
				ImGui::PushID(3000 + i);
				if (PrimaryButton("Join")) JoinGame(games[i].address + (games[i].mapId.empty() ? "" : "/" + games[i].mapId));
				ImGui::SameLine();
				ImGui::Text("%s is hosting %s", games[i].host.c_str(), games[i].mapName.c_str());
				ImGui::PopID();
			}
		}
		if (busy) ImGui::ProgressBar(progress_.load(), ImVec2(-1, 0));
		ImGui::Separator();
		ImGui::TextDisabled("Or do it with a code:");

		SectionTitle("STEP 1: GET ON THE SAME NETWORK AS THE HOST");
		ImGui::TextWrapped("In the same house and on the same router as the host? You're already there. Skip to step 2.");
		if (vlans.empty())
		{
			ImGui::TextWrapped("Install the free Radmin VPN app, hit Join Network in it, and type the network name and password the host sent you. "
				"Skip this step if the host opened their router instead.");
			if (ImGui::Button("Get Radmin VPN (opens browser)"))
				ShellExecuteA(nullptr, "open", kRadminUrl, nullptr, nullptr, SW_SHOWNORMAL);
			ImGui::SameLine();
			if (ImGui::Button("Check again")) RefreshVlans();
		}
		else
		{
			ImGui::TextColored(kGood, "%s is running on this PC.", vlans[0].first.c_str());
			ImGui::TextWrapped("In the Radmin VPN window, hit Join Network and type the network name and password the host sent you. "
				"You're in when the host shows up in your Radmin list.");
		}

		SectionTitle("STEP 2: PASTE THE CODE THE HOST SENT YOU");
		ImGui::PushItemWidth(300);
		bool enter = ImGui::InputTextWithHint("##join", "Paste the host's code here", &joinBuf_, ImGuiInputTextFlags_EnterReturnsTrue);
		ImGui::PopItemWidth();
		ImGui::SameLine();
		if (PrimaryButton("Join") || enter) JoinGame(joinBuf_);
		ImGui::TextWrapped("Wait until the host is in the map, then hit Join. If you don't have the map, the plugin installs it first, then you hit Join again. "
			"If joining fails right after an install, restart Rocket League once and try again.");

		RenderJoinPasswordHelp();
		return;
	}

	// ================= Hosting =================
	if (maps.empty())
	{
		ImGui::TextDisabled("Install a map on the Workshop Maps or Browse tab first.");
		return;
	}
	ResolveHostMap(maps);

	SectionTitle("STEP 1: GET EVERYONE ON THE SAME NETWORK");
	if (vlans.empty())
	{
		ImGui::TextWrapped("For friends in other houses, the easiest way with no router work: everybody installs the free Radmin VPN app. You create a network in it "
			"and give your friends the network name and password so they can join it. Then hit Check again.");
		if (ImGui::Button("Get Radmin VPN (opens browser)"))
			ShellExecuteA(nullptr, "open", kRadminUrl, nullptr, nullptr, SW_SHOWNORMAL);
		ImGui::SameLine();
		if (ImGui::Button("Check again")) RefreshVlans();
	}
	else
	{
		for (int i = 0; i < (int)vlans.size(); ++i)
		{
			ImGui::PushID(2000 + i);
			ImGui::Text("%s found. Your address: %s", vlans[i].first.c_str(), vlans[i].second.c_str());
			ImGui::SameLine();
			if (Trim(ip) == vlans[i].second) ImGui::TextColored(kGood, "In use");
			else if (ImGui::SmallButton("Use this address"))
			{
				std::lock_guard<std::mutex> lock(mutex_);
				shareIp_ = vlans[i].second;
			}
			ImGui::PopID();
		}
		ImGui::TextWrapped("For friends in other houses, do this once in the Radmin VPN window:");
		ImGui::BulletText("You: hit Create Network and make up a network name and a password.");
		ImGui::BulletText("Send your friends that name and password.");
		ImGui::BulletText("Each friend: installs Radmin VPN, hits Join Network, types them in.");
		ImGui::TextWrapped("When a friend shows up in your Radmin list, they can reach you. Nobody touches a router. "
			"You don't type this address anywhere, it's already in your code below.");
	}
	if (!localIp.empty())
	{
		ImGui::Spacing();
		ImGui::Text("Same house, same router? Your address at home: %s", localIp.c_str());
		ImGui::SameLine();
		if (Trim(ip) == localIp) ImGui::TextColored(kGood, "In use");
		else if (ImGui::SmallButton("Use this address##home"))
		{
			std::lock_guard<std::mutex> lock(mutex_);
			shareIp_ = localIp;
		}
		ImGui::TextWrapped("Works for anyone on the same router as you, with nothing extra to install. It won't reach friends in another house. "
			"If Windows asks to let Rocket League through the firewall, say yes.");
	}
	if (ImGui::TreeNode("Not using Radmin? Use your router instead"))
	{
		ImGui::PushItemWidth(200);
		if (ImGui::InputTextWithHint("##ip", "Your IP address", &ip))
		{
			std::lock_guard<std::mutex> lock(mutex_);
			shareIp_ = ip;
		}
		ImGui::PopItemWidth();
		ImGui::SameLine();
		if (ImGui::Button("Find my IP")) FindPublicIp();
		if (ImGui::Button("Open my router port automatically")) TryOpenPort();
		ImGui::TextWrapped("If the router refuses, forward UDP port 7777 to this PC in your router settings.");
		ImGui::TreePop();
	}

	SectionTitle("STEP 2: PICK THE MAP");
	RenderHostMapPicker(maps);

	SectionTitle("STEP 3: SEND YOUR FRIENDS THIS CODE");
	if (Trim(ip).empty())
		ImGui::TextDisabled("Your code shows up here once step 1 is done.");
	else
	{
		std::string code = Trim(ip) + ":" + std::to_string(kPort);
		if (!maps[hostMap_].id.empty()) code += "/" + maps[hostMap_].id;
		bool usingVlan = false;
		for (const auto& v : vlans) if (v.second == Trim(ip)) usingVlan = true;
		ImGui::Text("Your code: %s", code.c_str());
		ImGui::SameLine();
		if (PrimaryButton("Copy code"))
		{
			ImGui::SetClipboardText(code.c_str());
			SetStatus("Code copied. Send it to your friends.");
		}
		ImGui::SameLine();
		if (ImGui::Button("Copy invite"))
		{
			const std::string invite =
				"Join my Rocket League workshop map!\n"
				"1. Get the Workshop Maps 2.0 plugin: " + std::string(kPluginDownloadUrl) + "\n"
				"   Drop it in your BakkesMod plugins folder (BakkesMod > File > Open BakkesMod folder > plugins).\n"
				"2. Launch Rocket League with anti-cheat off, press F6 and type: plugin load workshopmaps2\n"
				+ std::string(usingVlan ? "3. Install Radmin VPN (free) and join my network in it. I'll send you the network name and password.\n" : "") +
				std::string(usingVlan ? "4" : "3") + ". F2 > Plugins > Workshop Maps 2.0 > Open, go to Play with Friends, pick \"I'm joining\", paste this code and hit Join:\n"
				+ code;
			ImGui::SetClipboardText(invite.c_str());
			SetStatus("Invite copied. Paste it to your friend.");
		}
		RenderHostMapWarning(maps, busy);
		ImGui::TextWrapped("Text it or Discord it to them. They open this tab, pick \"I'm joining\" and paste it there. "
			"\"Copy invite\" is the same code plus setup steps, for friends who don't have the plugin yet.");
	}

	SectionTitle("STEP 4: START THE GAME");
	const int matchReady = MatchReadyState(maps[hostMap_].file);
	if (matchReady == 0)
		ImGui::TextDisabled("Checking if this map can be hosted...");
	else if (matchReady == 2)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
		ImGui::TextWrapped("This map isn't built for matches. It has no kickoff spot for the game to use, "
			"and hosting it will probably crash Rocket League. Pick a different map to play with friends.");
		ImGui::PopStyleColor();
		if (ImGui::Button("Host anyway")) HostGame(maps[hostMap_]);
	}
	else
	{
		if (PrimaryButton("Host this map")) HostGame(maps[hostMap_]);
		ImGui::SameLine();
		ImGui::TextDisabled("You go first. Once you're in the map, your friends hit Join.");
		ImGui::TextWrapped("Friends on your network (same house, or the same Radmin network) don't even need the code. They pick \"I'm joining\" and hit \"Find games on my network\".");
	}
	RenderHostPasswordHelp();
}

void WorkshopMaps::SetImGuiContext(uintptr_t ctx)
{
	ImGui::SetCurrentContext(reinterpret_cast<ImGuiContext*>(ctx));
}

bool WorkshopMaps::ShouldBlockInput()
{
	return ImGui::GetIO().WantCaptureMouse || ImGui::GetIO().WantCaptureKeyboard;
}

void WorkshopMaps::OnOpen()
{
	windowOpen_ = true;
	dirBuf_ = MapsDir().string();
	RefreshMaps();
	RefreshZips();
	CheckTextures();
	RefreshVlans();
	triedTextureZips_.clear();
	CheckForUpdate();
}

void WorkshopMaps::RenderSettings()
{
	ImGui::TextUnformatted("Install and play workshop maps without touching the console.");
	if (ImGui::Button("Open Workshop Maps"))
	{
		gameWrapper->Execute([this](GameWrapper*) { cvarManager->executeCommand("togglemenu " + GetMenuName()); });
	}
	ImGui::Spacing();
	RenderOpenKey();
}

// Asks BakkesMod, on the game's own thread, what the picked key does right now. With findOurs it first looks
// for a key that already opens the window, so the box starts on the key you actually use.
void WorkshopMaps::LookUpOpenKey(bool findOurs)
{
	const int picked = openKey_;
	gameWrapper->Execute([this, picked, findOurs](GameWrapper*) {
		const std::string command = "togglemenu " + GetMenuName();
		int ours = -1;
		if (findOurs)
			for (int i = 0; i < kOpenKeyCount && ours < 0; ++i)
				if (Lower(Trim(cvarManager->getBindStringForKey(kOpenKeys[i]))) == command) ours = i;
		const std::string now = Trim(cvarManager->getBindStringForKey(kOpenKeys[ours >= 0 ? ours : picked]));
		std::lock_guard<std::mutex> lock(mutex_);
		openKeyNow_ = now;
		if (ours >= 0) openKeyOurs_ = ours;
	});
}

// "Key that opens Workshop Maps", with a box to pick the key and a button to set it.
void WorkshopMaps::RenderOpenKey()
{
	const std::string command = "togglemenu " + GetMenuName();
	const auto now = std::chrono::steady_clock::now();
	if (!openKeyFound_ || now - openKeyCheckedAt_ > std::chrono::seconds(1))
	{
		LookUpOpenKey(!openKeyFound_);
		openKeyFound_ = true;
		openKeyCheckedAt_ = now;
	}
	std::string doesNow;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (openKeyOurs_ >= 0) { openKey_ = openKeyOurs_; openKeyOurs_ = -1; }
		doesNow = openKeyNow_;
	}

	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Key that opens Workshop Maps:");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(110.f);
	if (ImGui::BeginCombo("##wm_openkey", kOpenKeys[openKey_]))
	{
		for (int i = 0; i < kOpenKeyCount; ++i)
			if (ImGui::Selectable(kOpenKeys[i], i == openKey_) && i != openKey_)
			{
				openKey_ = i;
				{
					std::lock_guard<std::mutex> lock(mutex_);
					openKeyNow_.clear();
				}
				LookUpOpenKey(false);
				openKeyCheckedAt_ = now;
			}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	const std::string key = kOpenKeys[openKey_];
	if (ImGui::Button("Set key"))
	{
		gameWrapper->Execute([this, key, command](GameWrapper*) {
			// Only one key should open the window, so take it off any other key from the list first.
			for (int i = 0; i < kOpenKeyCount; ++i)
				if (key != kOpenKeys[i] && Lower(Trim(cvarManager->getBindStringForKey(kOpenKeys[i]))) == command)
					cvarManager->removeBind(kOpenKeys[i]);
			cvarManager->setBind(key, command);
			cvarManager->executeCommand("writeconfig", false);
			std::lock_guard<std::mutex> lock(mutex_);
			openKeyNow_ = command;
		});
	}

	if (Lower(doesNow) == command)
		ImGui::TextColored(ImVec4(0.45f, 0.85f, 0.45f, 1.f), "%s opens Workshop Maps.", key.c_str());
	else if (doesNow.empty())
		ImGui::TextDisabled("%s isn't set to anything. Hit Set key and it opens Workshop Maps.", key.c_str());
	else
	{
		const bool oldLoader = Lower(doesNow).find("workshopmaploader") != std::string::npos;
		ImGui::TextWrapped("%s is used by %s right now. Hit Set key to make it open Workshop Maps 2.0 instead.",
			key.c_str(), oldLoader ? "the old Workshop Map Loader" : ("something else (" + doesNow + ")").c_str());
	}
}

void WorkshopMaps::Render()
{
	PushTheme();
	ImGui::SetNextWindowSize(ImVec2(640, 760), ImGuiCond_FirstUseEver);
	if (ImGui::Begin(GetMenuTitle().c_str(), &windowOpen_, ImGuiWindowFlags_NoCollapse))
		RenderBody();
	ImGui::End();
	PopTheme();

	if (!windowOpen_)
		cvarManager->executeCommand("togglemenu " + GetMenuName());
}

void WorkshopMaps::RenderBody()
{
	// Copy shared state once per frame so the UI never holds the lock.
	std::vector<MapEntry> maps;
	std::vector<ZipEntry> zips;
	std::string status;
	bool statusIsError = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		maps = maps_;
		zips = zips_;
		status = status_;
		statusIsError = statusIsError_;
	}
	const bool busy = busy_;

	retiredThumbs_.clear();   // last frame has been drawn, so pictures dropped during it can go now

	// Names from the Browse list, so installed maps can be recognised and reinstalled through the plugin.
	LoadCatalog(false);
	if (catalogVersion_ != catalogIndexSeen_)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		catalogIndexSeen_ = catalogVersion_;
		catalogIndex_.clear();
		catalogById_.clear();
		for (const CatalogEntry& e : catalog_)
			if (e.id != kTexturesMapId)
			{
				catalogIndex_.push_back({ NameKey(e.name), e.id, e.name + (e.author.empty() ? "" : " by " + e.author) });
				catalogById_[e.id] = { e.image, CatalogInfoLine(e) };
			}
	}
	// A reinstall just finished: move the favorite star and "last played" from the old copy to the fresh one.
	{
		std::vector<std::pair<std::string, fs::path>> done;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			done.swap(replaced_);
		}
		bool changed = false;
		for (const auto& pair : done)
			for (const MapEntry& m : maps)
			{
				if (m.file.parent_path() != pair.second || m.file.string() == pair.first) continue;
				if (favorites_.erase(pair.first)) { favorites_.insert(m.file.string()); changed = true; }
				if (auto played = lastPlayed_.find(pair.first); played != lastPlayed_.end())
				{
					lastPlayed_[m.file.string()] = played->second;
					lastPlayed_.erase(pair.first);
					changed = true;
				}
				break;
			}
		if (changed) SaveState();
	}
	// Reinstalls run one at a time.
	if (!busy && !busy_ && !reinstallQueue_.empty())
	{
		const auto next = reinstallQueue_.front();
		reinstallQueue_.erase(reinstallQueue_.begin());
		{
			std::lock_guard<std::mutex> lock(mutex_);
			replaceId_ = next.first;
			replaceOld_ = next.second;
		}
		replaceArmed_ = true;
		InstallFromInput(next.first);
	}
	else if (replaceArmed_ && !busy && !busy_ && reinstallQueue_.empty())
	{
		// Nothing is installing any more, so forget the old copy. A later normal install must not replace anything.
		std::lock_guard<std::mutex> lock(mutex_);
		replaceId_.clear();
		replaceOld_.clear();
		replaceArmed_ = false;
	}

	std::stable_sort(maps.begin(), maps.end(), [this](const MapEntry& a, const MapEntry& b) {
		const std::string ka = a.file.string(), kb = b.file.string();
		const bool fa = favorites_.count(ka) > 0, fb = favorites_.count(kb) > 0;
		if (fa != fb) return fa;
		const auto pa = lastPlayed_.find(ka), pb = lastPlayed_.find(kb);
		const long long ta = pa == lastPlayed_.end() ? 0 : pa->second, tb = pb == lastPlayed_.end() ? 0 : pb->second;
		return ta > tb;
	});

	// ---- Update banner ----
	if (updated_)
		ImGui::TextColored(kGood, "Update installed. Restart Rocket League to finish.");
	else if (latestBuild_ > WM_BUILD && WM_BUILD > 0)
	{
		ImGui::TextColored(kWarn, "A newer version is out.");
		ImGui::SameLine();
		if (updating_) ImGui::TextDisabled("Updating...");
		else if (PrimaryButton("Update now")) InstallUpdate();
	}

	// ---- Crash helper ----
	if (!crashLog_.empty())
	{
		ImGui::PushStyleColor(ImGuiCol_Text, kBad);
		ImGui::TextWrapped("Rocket League crashed last time%s%s. The crash was in %s.",
			crashMap_.empty() ? "" : " on ", crashMap_.c_str(), crashCulprit_.c_str());
		ImGui::PopStyleColor();
		if (crashPlugin_ == "workshopmaps2")
		{
			if (ImGui::SmallButton("That's this plugin. Report it"))
				ShellExecuteA(nullptr, "open", kIssuesUrl, nullptr, nullptr, SW_SHOWNORMAL);
			ImGui::SameLine();
		}
		else if (!crashPlugin_.empty())
		{
			if (ImGui::SmallButton("Turn that plugin off"))
			{
				const std::string command = "plugin unload " + crashPlugin_;
				gameWrapper->Execute([this, command](GameWrapper*) { cvarManager->executeCommand(command); });
				SetStatus("Turned off " + crashPlugin_ + " until the game restarts. To keep it off, untick it in F2 > Plugins > Plugin Manager.");
			}
			ImGui::SameLine();
		}
		if (ImGui::SmallButton("Dismiss"))
		{
			dismissedCrash_ = crashLog_;
			crashLog_.clear();
			SaveState();
		}
	}

	// ---- Workshop textures ----
	const int texturesMissing = texturesMissing_;
	if (texturesMissing > 0)
	{
		ImGui::TextColored(kWarn, "Workshop textures missing (%d of %d). Maps can look black or pink without them.",
			texturesMissing, (int)IM_ARRAYSIZE(kTextureFiles));
		if (texturesBusy_)
			ImGui::TextDisabled("Installing textures...");
		else if (textureDownload_)
		{
			ImGui::TextDisabled("Downloading textures...");
			ImGui::ProgressBar(textureProgress_.load(), ImVec2(-1, 0));
		}
		else
		{
			if (PrimaryButton("Install textures")) DownloadTextures();
			ImGui::SameLine();
			if (ImGui::Button("Download in browser"))
			{
				ShellExecuteA(nullptr, "open", kTexturesUrl, nullptr, nullptr, SW_SHOWNORMAL);
				textureWatch_ = true;
				textureWatchSince_ = ImGui::GetTime();
				textureWatchFrom_ = fs::file_time_type::clock::now();
			}
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Backup plan. Download the zip, and for the next 20 minutes the plugin picks it up from your Downloads folder by itself.");
			if (textureWatch_) ImGui::TextDisabled("Watching your Downloads folder for the textures zip...");
		}
		PollTextureZip();
	}
	size_t textureDupeCount = 0;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		textureDupeCount = textureDupes_.size();
	}
	if (textureDupeCount > 0)
	{
		ImGui::TextColored(kWarn, "%d texture files are in the wrong place. That causes 'Ambiguous package name' popups.", (int)textureDupeCount);
		ImGui::SameLine();
		if (ImGui::SmallButton("Fix it"))
		{
			int fixed = FixTextureDuplicates();
			SetStatus("Fixed " + std::to_string(fixed) + " texture files. Restart Rocket League.");
		}
	}

	if (!ImGui::BeginTabBar("##tabs")) return;
	if (ImGui::BeginTabItem("My Maps"))
	{
	// ---- Install by number ----
	SectionTitle("INSTALL A MAP");
	ImGui::PushItemWidth(260);
	bool enter = ImGui::InputTextWithHint("##mapid", "Map number or link (ex: 298)", &inputBuf_, ImGuiInputTextFlags_EnterReturnsTrue);
	ImGui::PopItemWidth();
	ImGui::SameLine();
	if (busy)
		ImGui::TextUnformatted("Working...");
	else if (PrimaryButton("Install") || enter)
	{
		InstallFromInput(inputBuf_);
		inputBuf_.clear();
	}
	ImGui::SameLine();
	if (ImGui::Button("Browse maps")) gotoBrowse_ = true;
	ImGui::TextDisabled("The number is the end of the map's page address: bakkesplugins.com/maps/298");

	if (busy) ImGui::ProgressBar(progress_.load(), ImVec2(-1, 0));
	StatusLine(status, statusIsError);

	// ---- My maps ----
	SectionTitle("MY MAPS");
	ImGui::SameLine();
	ImGui::TextDisabled("%d", (int)maps.size());
	ImGui::SameLine();
	ImGui::PushItemWidth(180);
	ImGui::InputTextWithHint("##filter", "Search", &filterBuf_);
	ImGui::PopItemWidth();
	ImGui::SameLine();
	if (ImGui::Button("Refresh")) { RefreshMaps(); RefreshZips(); CheckTextures(); RefreshVlans(); }
	ImGui::SameLine();
	if (ImGui::Button("Open folder"))
		ShellExecuteW(nullptr, L"open", MapsDir().wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);

	int duplicateCount = 0;
	for (const MapEntry& m : maps) if (m.duplicate) ++duplicateCount;
	if (duplicateCount > 0)
	{
		ImGui::TextColored(kWarn, "%d maps have duplicate copies. Duplicates can crash the game on load.", duplicateCount);
		if (ImGui::Button("Clean up duplicates (keeps the newest copy)"))
		{
			int moved = CleanDuplicates();
			SetStatus("Moved " + std::to_string(moved) + (moved == 1 ? " duplicate copy" : " duplicate copies") + " to the backup folder. Restart Rocket League before playing.");
		}
	}

	// Maps that didn't come through the plugin have no map number, so a friend's plugin can't fetch them.
	// Work out which of those are in the Browse list and can be swapped for a fresh copy.
	std::vector<int> matchId(maps.size(), 0);
	std::vector<std::string> matchLabel(maps.size());
	int unlinked = 0, fixable = 0;
	for (int i = 0; i < (int)maps.size(); ++i)
	{
		if (!maps[i].id.empty()) continue;
		++unlinked;
		matchId[i] = MatchCatalog(maps[i].name, matchLabel[i]);
		if (matchId[i] > 0) ++fixable;
	}
	if (!reinstallQueue_.empty())
	{
		ImGui::TextColored(kAccent, "Reinstalling maps through the plugin. %d left after this one.", (int)reinstallQueue_.size());
		ImGui::SameLine();
		if (ImGui::SmallButton("Stop after this one")) reinstallQueue_.clear();
	}
	else if (unlinked > 0)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
		ImGui::TextWrapped("%d of your maps weren't installed through the plugin. When you host one of those, your friends' plugins can't download it for them.", unlinked);
		ImGui::PopStyleColor();
		if (fixable > 0)
		{
			const std::string label = "Reinstall " + std::to_string(fixable) + (fixable == 1 ? " map" : " maps") + " through the plugin";
			if (ImGui::Button(label.c_str()) && !busy)
				for (int i = 0; i < (int)maps.size(); ++i)
					if (matchId[i] > 0) QueueReinstall(std::to_string(matchId[i]), maps[i].file);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Downloads a fresh copy of each one from bakkesplugins and moves your old copy to the backup folder.\nDo this from the main menu, not while you're in one of those maps.");
		}
		if (unlinked > fixable)
		{
			if (fixable > 0) ImGui::SameLine();
			ImGui::TextDisabled("%d couldn't be found on bakkesplugins by name.", unlinked - fixable);
		}
	}

	const std::string filter = Lower(filterBuf_);
	if (ToggleButton("Free play mode", freeplayMode_))
	{
		freeplayMode_ = !freeplayMode_;
		cvarManager->getCvar("wm_freeplay").setValue(freeplayMode_ ? 1 : 0);
		cvarManager->executeCommand("writeconfig", false);
	}
	ImGui::SameLine();
	ImGui::TextDisabled(freeplayMode_ ? "Maps load as Free Play, with a ball and your free play bindings."
	                                  : "Loads maps as Free Play, with a ball and your free play bindings.");
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Free Play takes over the reset shot button, so maps that use it for their own games can't start them.");
	if (freeplayMode_)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, kWarn);
		ImGui::TextWrapped("Heads up: this doesn't work on every map. It's best on maps that play like a normal arena. "
			"If a map has its own mini games or checkpoints and reset shot does nothing, turn this off and load it again.");
		ImGui::PopStyleColor();
	}
	else
		ImGui::TextDisabled("Doesn't work on every map. Best on maps that play like a normal arena.");

	const bool ringFix = ringFix_;
	if (ToggleButton("Ball height ring fix", ringFix))
	{
		ringFix_ = !ringFix;
		ringStopped_ = false;   // switching it back on gives it another go
		cvarManager->getCvar("wm_ringfix").setValue(ringFix ? 0 : 1);
		cvarManager->executeCommand("writeconfig", false);
		if (!ringFix) gameWrapper->Execute([this](GameWrapper*) { TurnOffOldRingPlugin(); });
	}
	ImGui::SameLine();
	{
		std::string ringNote;
		bool ringOffHere = false;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			ringNote = ringNote_;
			ringOffHere = !ringOffMaps_.empty();
		}
		if (!ringFix || ringNote.empty())
			ImGui::TextDisabled("Makes the game's own ring under the ball show the right height on raised floors. Experimental.");
		else
			ImGui::TextDisabled("%s", ringNote.c_str());
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Experimental. It changes the game's own ring, so it sits on the floor and goes under cars.\n"
				"If anything looks wrong to it, it turns itself off. If maps start crashing, turn it off here.");
		if (ringFix && ringOffHere)
		{
			ImGui::SameLine();
			if (ImGui::SmallButton("Allow it on every map again"))
			{
				{
					std::lock_guard<std::mutex> lock(mutex_);
					ringOffMaps_.clear();
				}
				SaveRingOffMaps();
				gameWrapper->Execute([this](GameWrapper*) { ringMap_.clear(); });   // look at this map afresh
			}
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("The fix is switched off on maps where the game crashed while it was on.\nThis clears that list.");
		}
	}

	// The list takes whatever room is left, so the sections and footer below it stay on screen.
	const float listHeight = (std::max)(180.f, ImGui::GetContentRegionAvail().y - 185.f);
	ImGui::BeginChild("##maps", ImVec2(0, listHeight), true);
	if (maps.empty())
		ImGui::TextWrapped("No maps yet. Type a map number above and hit Install.");
	const float rowThumbH = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y + ImGui::GetTextLineHeight();
	bool anyThumbHovered = false;
	for (int i = 0; i < (int)maps.size(); ++i)
	{
		const MapEntry& map = maps[i];
		if (!filter.empty() && Lower(map.name).find(filter) == std::string::npos) continue;
		ImGui::PushID(i);

		// The picture and the second line come from the Browse list, when this map is in it.
		const int catalogId = !map.id.empty() ? std::atoi(map.id.c_str()) : matchId[i];
		const CatalogPic* pic = nullptr;
		if (catalogId > 0)
			if (auto it = catalogById_.find(catalogId); it != catalogById_.end()) pic = &it->second;
		const bool hasPicture = pic && !pic->image.empty();
		if (DrawRowThumb(hasPicture ? catalogId : 0, hasPicture ? pic->image : std::string(), rowThumbH) && hasPicture)
		{
			anyThumbHovered = true;
			if (hoverId_ != catalogId)
			{
				hoverId_ = catalogId;
				hoverSince_ = ImGui::GetTime();
			}
			ImGui::BeginTooltip();
			DrawBigPicture(catalogId, pic->image, ImGui::GetTime() - hoverSince_ > 0.25);
			ImGui::EndTooltip();
		}
		ImGui::SameLine();
		const float textX = ImGui::GetCursorPosX();   // positions inside a group count from where the group starts
		ImGui::BeginGroup();
		if (PrimaryButton("Play")) LoadMap(map);
		ImGui::SameLine();
		ImGui::TextUnformatted(map.name.c_str());
		if (map.duplicate)
		{
			ImGui::SameLine();
			ImGui::TextColored(kWarn, "(duplicate)");
		}
		const std::string key = map.file.string();
		const bool favorite = favorites_.count(key) > 0;

		// Fresh copy from bakkesplugins, replacing this one. Works when the map has a number or its name is in the Browse list.
		const std::string reinstallId = !map.id.empty() ? map.id : (matchId[i] > 0 ? std::to_string(matchId[i]) : std::string());
		if (!reinstallId.empty())
		{
			ImGui::SameLine(ImGui::GetWindowContentRegionWidth() - textX - 275);
			if (ImGui::SmallButton("Reinstall") && !busy) QueueReinstall(reinstallId, map.file);
			if (ImGui::IsItemHovered())
			{
				if (map.id.empty())
					ImGui::SetTooltip("Download a fresh copy through the plugin and replace this one.\nMatched to: %s (map %s)\nAfter this, friends' plugins can get the map by themselves.", matchLabel[i].c_str(), reinstallId.c_str());
				else
					ImGui::SetTooltip("Download a fresh copy of map %s and replace this one.", reinstallId.c_str());
			}
		}
		ImGui::SameLine(ImGui::GetWindowContentRegionWidth() - textX - 195);
		if (favorite) ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
		const bool toggled = ImGui::SmallButton(favorite ? "Favorited" : "Favorite");
		if (favorite) ImGui::PopStyleColor();
		if (toggled)
		{
			if (favorite) favorites_.erase(key); else favorites_.insert(key);
			SaveState();
		}
		ImGui::SameLine(ImGui::GetWindowContentRegionWidth() - textX - 110);
		if (confirmDeletePath_ == key)
		{
			if (ImGui::SmallButton("Yes, delete"))
			{
				std::error_code ec;
				const fs::path root = MapsDir();
				const bool ownFolder = !map.folder.empty() && map.folder != root && map.folder.parent_path() == root;
				if (ownFolder && fs::exists(map.folder / "mapname.txt", ec))
					fs::remove_all(map.folder, ec);   // a folder the plugin made: it holds this map and nothing else
				else if (ownFolder)
				{
					// Someone else made this folder and it may hold more than this one map, so it's moved, not wiped.
					if (MoveToBackup(map.folder)) SetStatus("That folder wasn't made by the plugin, so it was moved to " + BackupDir().string() + " in case anything else was in it.");
					else SetStatus("Couldn't move that map's folder. If the map is loaded right now, leave it and try again.", true);
				}
				else
					fs::remove(map.file, ec);
				confirmDeletePath_.clear();
				favorites_.erase(key);
				lastPlayed_.erase(key);
				mapBoost_.erase(key);
				SaveState();
				RefreshMaps();
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("No")) confirmDeletePath_.clear();
		}
		else if (ImGui::SmallButton("Delete"))
			confirmDeletePath_ = key;
		// Second line: who made it and what kind of map it is, or the file name when the Browse list doesn't know it.
		ImGui::TextDisabled("%s", (pic ? pic->info : map.file.filename().string()).c_str());
		// And on the right, the boost this map is played with. Click to step through the three choices.
		{
			const auto boostIt = mapBoost_.find(key);
			const int boost = boostIt == mapBoost_.end() ? 0 : boostIt->second;
			ImGui::SameLine(ImGui::GetWindowContentRegionWidth() - textX - 195);
			if (boost) ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
			const bool stepped = ImGui::SmallButton(boost == 1 ? "Boost: normal" : boost == 2 ? "Boost: unlimited" : "Boost: your setting");
			if (boost) ImGui::PopStyleColor();
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("The boost this map gets when you hit Play. Click to change it.\n\n"
					"Your setting: whatever the game is set to in Settings > Training.\n"
					"Normal: boost runs out and comes from pads. Maps like Eversax Olympics need this.\n"
					"Unlimited: boost never runs out.\n\n"
					"Only when you play by yourself. The game's own setting isn't changed.");
			if (stepped)
			{
				if (boost == 2) mapBoost_.erase(key); else mapBoost_[key] = boost + 1;
				SaveState();
			}
		}
		ImGui::EndGroup();
		ImGui::Separator();
		ImGui::PopID();
	}
	if (!anyThumbHovered) hoverId_ = 0;
	ImGui::EndChild();

	// ---- Known troublemaker ----
	// True Ball Height Indicator (a 2020 plugin) shows up at the top of crash reports on the current game. The
	// warning only shows while that plugin's own fix is switched on, so people who never use it don't see it.
	{
		const auto now = std::chrono::steady_clock::now();
		if (now - oldRingCheckedAt_ > std::chrono::seconds(2))
		{
			oldRingCheckedAt_ = now;
			CVarWrapper old = cvarManager->getCvar("BallHeight_Enabled");
			oldRingPluginOn_ = !old.IsNull() && old.getBoolValue();
		}
		if (oldRingPluginOn_)
		{
			ImGui::TextColored(kWarn, "The old True Ball Height Indicator plugin is on. It's a known cause of map crashes, and the ring fix above does the same job.");
			if (ImGui::SmallButton("Switch the old one off"))
			{
				oldRingPluginOn_ = false;
				gameWrapper->Execute([this](GameWrapper*) { TurnOffOldRingPlugin(); });
			}
		}
	}

	// ---- Backup: install from a zip already downloaded ----
	if (ImGui::CollapsingHeader("Install from a zip in my Downloads folder"))
	{
		ImGui::TextWrapped("Backup plan if the number install can't reach the site. Download the map zip in your browser, then pick it here.");
		if (zips.empty()) ImGui::TextDisabled("No .zip files found in Downloads.");
		for (int i = 0; i < (int)zips.size(); ++i)
		{
			ImGui::PushID(1000 + i);
			if (!busy && ImGui::SmallButton("Install"))
			{
				// Unpacking a big map takes a while, so it runs in the background and the window stays usable.
				const fs::path file = zips[i].file;
				const std::string name = file.stem().string();
				busy_ = true;
				progress_ = 0.f;
				SetStatus("Unpacking " + name + "...");
				BeginJob();
				std::thread([this, file, name]() {
					JobDone done;
					std::string error;
					const bool ok = InstallZip(file, name, error);
					busy_ = false;
					if (!ok) { SetStatus(error, true); return; }
					RefreshMaps();
					SetStatus("Installed " + name + ". Hit Play next to it in the list.");
				}).detach();
			}
			ImGui::SameLine();
			ImGui::TextUnformatted(zips[i].name.c_str());
			ImGui::PopID();
		}
	}

	// ---- Settings ----
	if (ImGui::CollapsingHeader("Settings"))
	{
		ImGui::TextUnformatted("Maps folder");
		ImGui::PushItemWidth(-1);
		ImGui::InputText("##dir", &dirBuf_);
		ImGui::PopItemWidth();
		if (ImGui::Button("Save folder"))
		{
			cvarManager->getCvar("wm_maps_dir").setValue(Trim(dirBuf_));
			cvarManager->executeCommand("writeconfig", false);
			dirBuf_ = MapsDir().string();
			RefreshMaps();
		}
		ImGui::SameLine();
		if (ImGui::Button("Use default (Rocket League mods folder)"))
		{
			cvarManager->getCvar("wm_maps_dir").setValue(std::string(""));
			cvarManager->executeCommand("writeconfig", false);
			dirBuf_ = MapsDir().string();
			RefreshMaps();
		}
		ImGui::Spacing();
		RenderOpenKey();
	}

		ImGui::EndTabItem();
	}
	const bool jumpToBrowse = gotoBrowse_;
	gotoBrowse_ = false;
	if (ImGui::BeginTabItem("Browse", nullptr, jumpToBrowse ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None))
	{
		RenderBrowseTab(maps, busy);
		StatusLine(status, statusIsError);
		ImGui::EndTabItem();
	}
	if (ImGui::BeginTabItem("Play with Friends"))
	{
		RenderFriendsTab(maps, busy);
		StatusLine(status, statusIsError);
		ImGui::EndTabItem();
	}
	ImGui::EndTabBar();

	ImGui::Spacing();
	ImGui::TextDisabled("Workshop Maps 2.0  build %d", WM_BUILD);
#ifndef WM_NO_SELF_UPDATE
	if (WM_BUILD > 0)
	{
		ImGui::SameLine();
		const int check = updateCheck_;
		if (check == 1) ImGui::TextDisabled("Checking...");
		else if (ImGui::SmallButton("Check for updates")) CheckForUpdate(true);
		if (check == 2)
		{
			ImGui::SameLine();
			if (latestBuild_ > WM_BUILD) ImGui::TextColored(kWarn, "Build %d is out. Update at the top.", latestBuild_.load());
			else ImGui::TextColored(kGood, "You're on the newest build.");
		}
		else if (check == 3)
		{
			ImGui::SameLine();
			ImGui::TextColored(kWarn, "Couldn't check. Try again in a minute.");
		}
	}
#endif
	ImGui::SameLine(ImGui::GetWindowContentRegionWidth() - 150);
	if (ImGui::SmallButton("Support the plugin"))
		ShellExecuteA(nullptr, "open", kSupportUrl, nullptr, nullptr, SW_SHOWNORMAL);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Free forever. If it made your life easier, tips are appreciated.");
}
