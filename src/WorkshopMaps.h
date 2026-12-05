#pragma once

#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "bakkesmod/plugin/pluginwindow.h"
#include "bakkesmod/plugin/PluginSettingsWindow.h"

#include <functional>
#include "bakkesmod/wrappers/ImageWrapper.h"
#include "RoomClient.h"
#include "GameRing.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct MapEntry
{
	std::string name;               // shown in the list
	std::filesystem::path file;     // the .upk that gets loaded
	std::filesystem::path folder;   // folder to delete when removing (empty for loose files)
	std::string id;                 // bakkesplugins map number, if installed through the plugin
	bool duplicate = false;         // another installed map uses the same file name
};

// One map in the Browse tab's list.
struct CatalogEntry
{
	int id = 0;                     // bakkesplugins map number
	std::string name;
	std::string author;
	int downloads = 0;
	std::string updated;            // YYYY-MM-DD
	std::string tags;               // comma separated
	std::string image;              // cover picture address, empty if the map has none
	std::string description;
	std::string search;             // lowercase text the search box looks through
};

// A Browse list map boiled down to what's needed to recognise an installed map by its name.
struct CatalogName
{
	std::string key;     // letters and numbers of the name, lowercase
	int id = 0;          // bakkesplugins map number
	std::string label;   // "Name by Author", for showing what it matched
};

// What the My Maps list shows for an installed map that's also in the Browse list.
struct CatalogPic
{
	std::string image;   // cover picture address, empty if the map has none
	std::string info;    // "by Author   |   Rings   |   #298"
};

// A hosted game found on the local network by the "Find games on my network" button.
struct FoundGame
{
	std::string address;   // ip:port
	std::string mapId;     // bakkesplugins map number, may be empty
	std::string mapName;
	std::string host;      // the host's player name
};

struct ZipEntry
{
	std::string name;
	std::filesystem::path file;
};

class WorkshopMaps : public BakkesMod::Plugin::BakkesModPlugin,
                     public BakkesMod::Plugin::PluginWindow,
                     public BakkesMod::Plugin::PluginSettingsWindow
{
public:
	void onLoad() override;
	void onUnload() override;

	// Plugin window (F2 > Plugins > Workshop Maps > Open, or bind "togglemenu workshopmaps2")
	void Render() override;
	std::string GetMenuName() override { return "workshopmaps2"; }
	std::string GetMenuTitle() override { return "Workshop Maps 2.0"; }
	void SetImGuiContext(uintptr_t ctx) override;
	bool ShouldBlockInput() override;
	bool IsActiveOverlay() override { return true; }
	void OnOpen() override;
	void OnClose() override { windowOpen_ = false; }

	// Tab in the F2 settings menu
	void RenderSettings() override;
	std::string GetPluginName() override { return "Workshop Maps 2.0"; }

private:
	std::filesystem::path MapsDir();
	void RefreshMaps();
	void RefreshZips();
	void InstallFromInput(std::string input);
	void FetchPage(std::string id, int attempt);
	void DownloadZip(std::string id, std::string title, std::string url);
	bool InstallZip(const std::filesystem::path& zip, const std::string& folderName, std::string& error, std::filesystem::path* installedFolder = nullptr);
	void LoadMap(const MapEntry& map);
	void EnsureAutoload();
	std::filesystem::path BackupDir();
	void CheckTextures();
	void DownloadTextures();
	void InstallTexturesFromZip(const std::filesystem::path& zip);
	void PollTextureZip();
	int FixTextureDuplicates();
	void RefreshVlans();
	int MatchReadyState(const std::filesystem::path& mapFile);
	bool MoveToBackup(const std::filesystem::path& what);
	int CleanDuplicates();
	void RenderFriendsTab(const std::vector<MapEntry>& maps, bool busy);
	void RenderRoomHost(const std::vector<MapEntry>& maps, bool busy);
	void RenderRoomJoin(bool busy);
	void RenderHostMapPicker(const std::vector<MapEntry>& maps);
	void RenderHostMapWarning(const std::vector<MapEntry>& maps, bool busy);
	void RenderHostPasswordHelp();
	void RenderJoinPasswordHelp();
	void LoadRelays();
	void StartRoom(const MapEntry& map);
	void JoinRoom(const std::string& code, std::vector<RelayServer> only = {});
	void ResolveHostMap(const std::vector<MapEntry>& maps);
	void RefreshPublicRooms();
	void HostGame(const MapEntry& map);
	void JoinGame(const std::string& code, const std::string& roomCode = "", long long hostMapBytes = 0);
	void FindPublicIp();
	void TryOpenPort();
	void SpawnBall();
	void OnGameTick();
	void KeepMapBoost();
	void WatchResets();
	void FixBallRing();
	void RingNote(int stage, const std::string& text);
	void StopRingFix(const std::string& why);
	void MarkRingRunning();
	void ClearRingRunning();
	void LoadRingOffMaps();
	void SaveRingOffMaps();
	void TurnOffOldRingPlugin();
	void RenderOpenKey();
	void LookUpOpenKey(bool findOurs);
	void HostTick(int generation, int waited, bool freeRoam);
	void AnswerGameSearches();
	void FindLocalGames();
	std::filesystem::path StateFile();
	void LoadState();
	void SaveState();
	void MarkPlayed(const MapEntry& map);
	void CheckLastCrash();
	void RenderBody();
	void RenderBrowseTab(const std::vector<MapEntry>& maps, bool busy);
	void LoadCatalog(bool force);
	int MatchCatalog(const std::string& mapName, std::string& label);
	void QueueReinstall(const std::string& id, const std::filesystem::path& oldFile);
	std::shared_ptr<ImageWrapper> GetThumb(int id, const std::string& url, bool mayDownload);
	std::shared_ptr<ImageWrapper> GetSmallThumb(int id, const std::string& url);
	void FetchThumb(int id, const std::string& url);
	bool DrawRowThumb(int id, const std::string& url, float height);
	void DrawBigPicture(int id, const std::string& url, bool settled);
	void CheckForUpdate(bool manual = false);
	void InstallUpdate();
	void SetStatus(const std::string& text, bool isError = false);

	bool windowOpen_ = false;
	std::string inputBuf_;
	std::string dirBuf_;
	std::string filterBuf_;
	std::string confirmDeletePath_;
	std::set<std::string> favorites_;                 // map file paths the player starred
	std::map<std::string, int> mapBoost_;             // map file path -> boost to play it with: 1 normal, 2 unlimited (UI thread only)
	std::map<std::string, long long> lastPlayed_;     // map file path -> when it was last played
	std::string dismissedCrash_;                      // crash log the player already dismissed
	std::string crashLog_;                            // newest crash log with a crash in it, empty if none to show
	std::string crashCulprit_;                        // plain words: what the crash was in
	std::string crashPlugin_;                         // plugin name to unload, if a plugin caused it
	std::string crashMap_;                            // map that was loaded when it crashed
	int hostMap_ = 0;
	int hostMode_ = 0;
	std::string hostFilter_;           // search box over the host map picker
	int hostPlayers_ = 8;
	bool hostFreeRoam_ = false;        // host with no clock and unlimited boost
	bool hostOnlineFreeplay_ = false;  // free roam, but started with the settings the game's own Online Free Play uses
	int freeRoamGen_ = 0;              // bumped to stop an older free roam loop (game thread only)
	// Per-map boost, all on the game's own thread. LoadMap asks for a boost kind, and it takes hold once that map is up.
	int boostPending_ = -1;            // boost kind waiting for its map to finish loading, -1 for none
	int boostNow_ = 0;                 // boost kind being kept on the current map: 0 leave alone, 1 normal, 2 unlimited
	std::string boostExpect_;          // name the map being loaded should show up under
	std::string boostFrom_;            // map that was up when the load was asked for
	std::string boostMap_;             // map boostNow_ belongs to
	std::chrono::steady_clock::time_point boostPendingAt_{}, boostCheckedAt_{};
	// For working out what a map does to everyone's cars when one player messes up in a hosted game.
	std::map<std::string, Vector> watchLast_;   // player name -> where their car was on the last look
	std::chrono::steady_clock::time_point watchAt_{};
	std::set<int> ringLogged_;         // ring fix notes already written to the log on this map
	bool oldRingPluginOn_ = false;     // the old True Ball Height Indicator's own fix is switched on (UI thread only)
	std::chrono::steady_clock::time_point oldRingCheckedAt_{};
	std::string freeRoamMap_;          // the map free roam is running on
	bool freeplayMode_ = false;
	std::atomic<bool> ringFix_{ false };      // the "Ball height ring fix" switch
	std::atomic<bool> ringStopped_{ false };  // the fix turned itself off for this session after something went wrong
	// Everything below belongs to the game's own thread unless it says otherwise.
	gamering::Names ringNames_;        // the game's numbers for the names the fix needs
	std::chrono::steady_clock::time_point ringNamesAt_{};   // last time missing names were looked up
	void* ringSetFn_ = nullptr;        // the game function that changes a material setting, once found
	void* ringTraceFn_ = nullptr;      // the game function that finds the floor, once found
	bool ringTraceLooked_ = false;     // already looked for the trace function on this map
	bool ringSkipMap_ = false;         // this map is on the "game crashed here with the fix on" list
	bool ringRunning_ = false;         // the "fix is running here" note has been left for this map
	bool ringCallSeen_ = false;        // BakkesMod saw the game take a ring change (it watches the same door the fix uses)
	bool ringCallLogged_ = false;      // whether that has been written to the log yet
	int ringStage_ = -1;               // last thing written to the log, so each change is written once
	bool floorKnown_ = false;          // have we seen the car driving on a floor in this map yet
	float floorZ_ = 0.f;               // height of the surface the car last drove on
	std::string ringMap_;              // map all of the above belongs to
	std::string ringNote_;             // what the fix is doing right now, in plain words (guarded by mutex_)
	std::set<std::string> ringOffMaps_;   // maps where the game crashed while the fix was on (guarded by mutex_)
	int openKey_ = 0;                  // key picked in the "key that opens Workshop Maps" box (UI thread only)
	bool openKeyFound_ = false;        // looked for a key that already opens the window
	std::chrono::steady_clock::time_point openKeyCheckedAt_{};
	std::string openKeyNow_;           // what the picked key does right now (guarded by mutex_)
	int openKeyOurs_ = -1;             // key that already opens the window, once found (guarded by mutex_)
	std::string browseFilter_;
	int browseSort_ = 0;                              // 0 most downloaded, 1 newest, 2 name
	std::string browseTag_;                           // empty = every type
	bool gotoBrowse_ = false;                         // jump to the Browse tab on the next frame
	std::map<int, std::shared_ptr<ImageWrapper>> thumbs_;   // cover pictures loaded right now, by map number (UI thread only)
	std::vector<int> thumbOrder_;                     // oldest loaded picture first
	std::map<int, std::shared_ptr<ImageWrapper>> smallThumbs_;   // small pictures for the list rows, by map number (UI thread only)
	std::vector<int> smallOrder_;                     // oldest loaded small picture first
	std::map<int, double> thumbCheckAt_;              // when to next look on disk for a map's small picture
	std::vector<std::shared_ptr<ImageWrapper>> retiredThumbs_;   // pictures dropped this frame, let go at the start of the next one
	std::map<int, CatalogPic> catalogById_;           // picture and details by map number, for My Maps (UI thread only)
	int hoverId_ = 0;                                 // map the mouse is resting on in Browse
	double hoverSince_ = 0;
	std::vector<CatalogName> catalogIndex_;           // names from the Browse list, for matching installed maps (UI thread only)
	int catalogIndexSeen_ = -1;
	bool replaceArmed_ = false;                       // a reinstall has been started and its old copy is still on record
	std::vector<std::pair<std::string, std::filesystem::path>> reinstallQueue_;   // map number, old copy to replace (UI thread only)
	std::vector<CatalogEntry> catalogView_;           // the list as the window shows it (UI thread only)
	std::vector<std::pair<std::string, int>> catalogTags_;   // map type, how many maps have it
	int catalogSeen_ = -1;
	int catalogSortSeen_ = -1;
	std::chrono::steady_clock::time_point lastCatalogFetch_{};
	std::atomic<int> catalogVersion_{ 0 };
	std::atomic<int> catalogState_{ 0 };              // 0 not loaded, 1 loading, 2 ready, 3 couldn't load
	std::atomic<int> latestBuild_{ 0 };
	std::atomic<bool> beaconOn_{ false };             // hosting right now, so answer network searches
	std::atomic<bool> beaconThread_{ false };         // the thread that answers them is alive
	std::atomic<int> findState_{ 0 };                 // network search: 0 not run, 1 searching, 2 finished
	std::atomic<int> updateCheck_{ 0 };               // the Check for updates button: 0 not pressed, 1 checking, 2 got an answer, 3 couldn't check
	int friendsRole_ = 0;                             // Play with Friends: 0 hosting, 1 joining
	std::atomic<bool> updating_{ false };
	std::atomic<bool> updated_{ false };
	std::string joinBuf_;
	int friendsWay_ = 0;                              // Play with Friends: 0 room code, 1 Radmin, same house or router
	bool roomPublic_ = false;                         // list the next room for everyone to see
	std::string roomCodeBuf_;                         // room code typed on the joining screen
	bool relaysAsked_ = false;                        // the room server list has been requested this session
	RoomHost room_;                                   // the room this PC is hosting, if any
	std::atomic<int> roomJoinState_{ 0 };             // looking a room code up: 0 idle, 1 looking, 2 didn't work
	std::atomic<int> roomListState_{ 0 };             // public room list: 0 not asked, 1 asking, 2 got it, 3 couldn't reach the server
	std::string joinPassword_;         // only needed when the host has an old private match password saved
	std::string joinPasswordFor_;      // the host that password was sent to. It's dropped before joining anyone else
	std::string resumeJoin_;           // a join that's waiting on a map install, picked back up when the install ends
	std::string resumeRoom_;           // the room code that join came from, if it was a room
	std::string resumeMapId_;
	double resumeSince_ = 0;
	std::string hostMapFile_;          // the map picked for hosting, by file, so it stays picked when the list re-sorts
	bool roomIsPublic_ = false;        // what the open room was actually made as
	std::string shareIp_;              // guarded by mutex_ when written off the UI thread

	std::mutex mutex_;                 // guards everything below
	std::vector<MapEntry> maps_;
	std::vector<ZipEntry> zips_;
	std::vector<CatalogEntry> catalog_;
	std::set<int> thumbFailed_;                                 // pictures that wouldn't download, so we don't keep retrying
	std::set<int> smallFailed_;                                 // pictures that downloaded but couldn't be shrunk for the lists
	std::set<int> thumbBusy_;                                   // pictures being downloaded or shrunk right now
	std::vector<std::filesystem::path> textureDupes_;           // texture files that exist outside the main game folder
	std::map<std::string, int> matchReady_;                     // map file -> 0 checking, 1 built for matches, 2 not
	std::string replaceId_;                                     // map number being reinstalled over an old copy
	std::filesystem::path replaceOld_;                          // that old copy
	std::vector<std::pair<std::string, std::filesystem::path>> replaced_;   // old map file, folder of the fresh copy
	std::string beaconReply_;                                   // what a hosting PC answers when someone searches the network
	std::vector<RelayServer> relays_;                           // room servers, a built-in one until the list from GitHub arrives
	std::string roomJoinError_;                                 // why the last room code didn't work
	std::string pendingJoin_;                                   // a room was found, the UI thread connects to it on its next frame
	std::string pendingJoinRoom_;                               // the room code that address belongs to
	long long pendingJoinBytes_ = 0;                            // size of the host's map file, to compare with this PC's copy
	std::vector<PublicRoom> publicRooms_;                       // what the last look at the public room list turned up
	std::vector<FoundGame> foundGames_;                         // games the last network search turned up
	std::string localIp_;                                       // this PC's address on the home router, for friends in the same house
	std::vector<std::pair<std::string, std::string>> vlans_;    // virtual LAN app name, this PC's address in it
	std::string status_;
	bool statusIsError_ = false;

	std::atomic<bool> busy_{ false };
	std::atomic<int> texturesMissing_{ 0 };
	std::atomic<bool> texturesBusy_{ false };
	std::atomic<bool> textureDownload_{ false };      // the textures zip is downloading
	std::atomic<float> textureProgress_{ 0.f };
	double lastTexturePoll_ = 0;
	bool textureWatch_ = false;                       // "Download in browser" was pressed, so a new textures zip in Downloads is expected
	double textureWatchSince_ = 0;
	std::filesystem::file_time_type textureWatchFrom_{};   // only zips newer than this count
	std::chrono::steady_clock::time_point lastUpdateCheck_{};
	std::vector<std::filesystem::path> triedTextureZips_;
	std::atomic<float> progress_{ 0.f };
};
