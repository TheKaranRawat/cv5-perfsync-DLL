// MP modpack maker (rebuilt from the behaviour of Gedemon's CvGameCore_MPMPMaker.dll)
#include "CvGameCoreDLLPCH.h"
#include "Lua/CvLuaSupport.h"
#include "MPMPMaker.h"
#include <stdio.h>
#include <string>
#include <vector>
#pragma comment(lib, "advapi32.lib")

namespace
{
	typedef std::string Str;
	const char *const PACK = "Assets\\DLC\\MP_MODSPACK";

	void Log(Str msg)
	{
		for (size_t i = 0; i < msg.size(); ++i)
			if (msg[i] == '%')
				msg[i] = '_';
		FILogFile *pLog = LOGFILEMGR.GetLog("MPMPMaker.log", FILogFile::kDontTimeStamp);
		if (pLog)
			pLog->Msg(msg.c_str());
	}

	// Folder holding the game exe, so nothing depends on the current directory
	Str GamePath(const Str &rel)
	{
		char buf[MAX_PATH] = {0};
		GetModuleFileNameA(NULL, buf, MAX_PATH);
		Str s(buf);
		return s.substr(0, s.find_last_of('\\') + 1) + rel;
	}
	Str PackPath(const Str &rel) { return GamePath(Str(PACK) + "\\" + rel); }

	bool Exists(const Str &p) { return GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

	bool MakeDir(const Str &p)
	{
		return CreateDirectoryA(p.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
	}

	bool Copy(const Str &from, const Str &to)
	{
		if (CopyFileA(from.c_str(), to.c_str(), FALSE))
			return true;
		Log("COPY FAILED: " + from + " -> " + to);
		return false;
	}

	bool WriteText(const Str &path, const char *text, bool bReplace)
	{
		FILE *f = NULL;
		if (fopen_s(&f, path.c_str(), bReplace ? "w" : "a") != 0 || !f)
		{
			Log("WRITE FAILED: " + path);
			return false;
		}
		bool ok = fputs(text, f) >= 0 && fputc('\n', f) != EOF;
		return (fclose(f) == 0) && ok;
	}

	struct Entry
	{
		Str name;
		bool isDir;
	};

	std::vector<Entry> List(const Str &dir)
	{
		std::vector<Entry> out;
		WIN32_FIND_DATAA fd;
		HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
		if (h == INVALID_HANDLE_VALUE)
			return out;
		do
		{
			Entry e;
			e.name = fd.cFileName;
			e.isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
			if (e.name != "." && e.name != "..")
				out.push_back(e);
		} while (FindNextFileA(h, &fd));
		FindClose(h);
		return out;
	}

	bool EndsWith(const Str &s, const char *suffix)
	{
		size_t n = strlen(suffix);
		return s.size() >= n && _stricmp(s.c_str() + s.size() - n, suffix) == 0;
	}

	// Junction or symlink: deleting "through" one would wipe files outside the pack
	bool IsLink(const Str &p)
	{
		DWORD a = GetFileAttributesA(p.c_str());
		return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
	}

	// Stops a looping junction from overflowing the stack
	const size_t MAX_SOURCE_PATH = 1024;

	bool DeleteTree(const Str &dir)
	{
		if (IsLink(dir))
			return RemoveDirectoryA(dir.c_str()) != 0; // removes the link only
		std::vector<Entry> v = List(dir);
		for (size_t i = 0; i < v.size(); ++i)
		{
			Str p = dir + "\\" + v[i].name;
			if (v[i].isDir)
				DeleteTree(p);
			else
			{
				SetFileAttributesA(p.c_str(), FILE_ATTRIBUTE_NORMAL);
				DeleteFileA(p.c_str());
			}
		}
		return RemoveDirectoryA(dir.c_str()) != 0;
	}

	bool DeletePack()
	{
		Str pack = GamePath(PACK);
		if (!Exists(pack))
			return true;
		bool ok = DeleteTree(pack);
		Log(ok ? "Old modpack deleted" : "Could not fully delete old modpack");
		return ok;
	}

	// An empty file in Override hides the stock XML of the same name
	void BlankGameplayXml(const Str &dir)
	{
		std::vector<Entry> v = List(dir);
		for (size_t i = 0; i < v.size(); ++i)
		{
			if (v[i].isDir)
				BlankGameplayXml(dir + "\\" + v[i].name);
			else if (EndsWith(v[i].name, ".xml"))
			{
				FILE *f = NULL;
				if (fopen_s(&f, PackPath("Override\\" + v[i].name).c_str(), "w") == 0 && f)
					fclose(f);
			}
		}
	}

	// EUI's copy if installed, otherwise the BNW one
	bool CopyBaseUI(const char *eui, const char *stock, const char *file)
	{
		Str src = GamePath(eui);
		if (!Exists(src))
			src = GamePath(stock);
		return Copy(src, PackPath(Str("UI\\") + file));
	}

	bool CreatePack()
	{
		static const char *const PKG =
			"<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
			"<Civ5Package>\n"
			"  <GUID>{b5932ae4-0f4f-498f-9333-e2d31b20e095}</GUID>\n"
			"  <SteamApp>235580</SteamApp>\n"
			"  <Version>1</Version>\n"
			"  <Priority>300</Priority>\n"
			"  <Key>bf6d34a0074b7ad4b1d1716475f7f7fe</Key>\n"
			"  <PTags>\n    <Tag>Version</Tag>\n  </PTags>\n"
			"  <Name>\n    <Value language=\"en_US\">MP ModsPack</Value>\n  </Name>\n"
			"  <Description>\n    <Value language=\"en_US\">Multiplayer Modspack</Value>\n  </Description>\n"
			"  <UISkin name=\"Expansion2Primary\" set=\"Expansion2\" platform=\"Common\">\n"
			"    <GameplaySkin>\n      <Directory>UI</Directory>\n      <Directory>Mods</Directory>\n    </GameplaySkin>\n"
			"  </UISkin>\n"
			"</Civ5Package>";

		if (!MakeDir(GamePath(PACK)) || !MakeDir(PackPath("UI")) ||
			!MakeDir(PackPath("Override")) || !MakeDir(PackPath("Mods")) ||
			!WriteText(PackPath("MPModsPack.Civ5Pkg"), PKG, true))
		{
			Log("Could not create the modpack folder");
			return false;
		}

		bool ok = Copy(GamePath("Assets\\DLC\\Expansion2\\UI\\InGame\\InGame.lua"), PackPath("UI\\InGame.lua"));
		ok = CopyBaseUI("Assets\\DLC\\UI_bc1\\CityView\\CityView.lua",
						"Assets\\DLC\\Expansion2\\UI\\InGame\\CityView\\CityView.lua", "CityView.lua") &&
			 ok;
		ok = CopyBaseUI("Assets\\DLC\\UI_bc1\\LeaderHead\\LeaderHeadRoot.lua",
						"Assets\\DLC\\Expansion2\\UI\\InGame\\LeaderHead\\LeaderHeadRoot.lua", "LeaderHeadRoot.lua") &&
			 ok;

		static const char *const GAMEPLAY[] = {
			"Assets\\Gameplay",
			"Assets\\DLC\\DLC_01\\Gameplay", "Assets\\DLC\\DLC_02\\Gameplay", "Assets\\DLC\\DLC_03\\Gameplay",
			"Assets\\DLC\\DLC_04\\Gameplay", "Assets\\DLC\\DLC_05\\Gameplay", "Assets\\DLC\\DLC_06\\Gameplay",
			"Assets\\DLC\\DLC_07\\Gameplay", "Assets\\DLC\\DLC_Deluxe\\Gameplay",
			"Assets\\DLC\\Expansion\\Gameplay", "Assets\\DLC\\Expansion2\\Gameplay"};
		for (int i = 0; i < sizeof(GAMEPLAY) / sizeof(GAMEPLAY[0]); ++i)
			BlankGameplayXml(GamePath(GAMEPLAY[i]));
		return ok;
	}

	Str Attribute(const Str &tag, const char *name)
	{
		Str key = Str(" ") + name + "=\"";
		size_t a = tag.find(key);
		if (a == Str::npos)
			return "";
		a += key.size();
		size_t b = tag.find('"', a);
		return b == Str::npos ? "" : tag.substr(a, b - a);
	}

	bool ModinfoMatches(const Str &path, const Str &id, const Str &version)
	{
		FILE *f = NULL;
		if (fopen_s(&f, path.c_str(), "rb") != 0 || !f)
			return false;
		char buf[4096];
		size_t n = fread(buf, 1, sizeof(buf), f);
		fclose(f);
		Str s(buf, n);
		size_t a = s.find("<Mod ");
		if (a == Str::npos)
			return false;
		Str tag = s.substr(a, s.find('>', a) - a);
		return _stricmp(Attribute(tag, "id").c_str(), id.c_str()) == 0 && Attribute(tag, "version") == version;
	}

	// "My Documents", read from the registry (shlobj.h does not compile with the DLL's headers)
	Str DocumentsPath()
	{
		HKEY key;
		if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders",
						  0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
			return "";
		char buf[MAX_PATH + 1] = {0};
		DWORD size = MAX_PATH, type = 0;
		LONG res = RegQueryValueExA(key, "Personal", NULL, &type, reinterpret_cast<LPBYTE>(buf), &size);
		RegCloseKey(key);
		return (res == ERROR_SUCCESS && type == REG_SZ) ? Str(buf) : Str();
	}

	Str FindModFolder(const Str &id, const Str &version)
	{
		Str docs = DocumentsPath();
		if (docs.empty())
			return "";
		Str mods = docs + "\\My Games\\Sid Meier's Civilization 5\\MODS";
		std::vector<Entry> dirs = List(mods);
		for (size_t i = 0; i < dirs.size(); ++i)
		{
			if (!dirs[i].isDir)
				continue;
			Str dir = mods + "\\" + dirs[i].name;
			std::vector<Entry> files = List(dir);
			for (size_t j = 0; j < files.size(); ++j)
				if (!files[j].isDir && EndsWith(files[j].name, ".modinfo") &&
					ModinfoMatches(dir + "\\" + files[j].name, id, version))
					return dir;
		}
		return "";
	}

	struct CopyState
	{
		std::vector<Str> banned; // XML stems that would clobber generated files
		int inGame, cityView, leader, failed;
	};

	bool IsGameDll(const Str &name)
	{
		return _strnicmp(name.c_str(), "CvGameCore", 10) == 0 && EndsWith(name, ".dll");
	}

	void CopyTree(const Str &from, const Str &to, CopyState &st);

	// Puts the DLL's folder (DLL, scripts, pdb, subfolders) in the pack root instead of Mods\.
	// The source mod in MODS is left as it is.
	void MoveDllFolder(const Str &from, const Str &to, const Str &modsDst, bool top, CopyState &st)
	{
		if (from.size() > MAX_SOURCE_PATH)
		{
			++st.failed;
			return;
		}
		std::vector<Entry> v = List(from);
		for (size_t i = 0; i < v.size(); ++i)
		{
			const Str &name = v[i].name;
			const char *n = name.c_str();
			if (name[0] == '.')
				continue;
			Str src = from + "\\" + name;
			Str dst = to + "\\" + name;
			if (v[i].isDir)
			{
				// never merge into the pack's own folders
				if (top && (!_stricmp(n, "UI") || !_stricmp(n, "Override") || !_stricmp(n, "Mods")))
				{
					MakeDir(modsDst + "\\" + name); // these stay under Mods\ as before
					CopyTree(src, modsDst + "\\" + name, st);
					continue;
				}
				MakeDir(dst);
				MoveDllFolder(src, dst, modsDst + "\\" + name, false, st);
			}
			else if (IsGameDll(name))
			{
				if (!Copy(src, PackPath("CvGameCore_Expansion2.dll")))
					++st.failed;
			}
			else if (!EndsWith(name, ".civ5pkg"))
			{
				if (!Copy(src, dst))
					++st.failed;
			}
		}
	}

	void CopyTree(const Str &from, const Str &to, CopyState &st)
	{
		if (from.size() > MAX_SOURCE_PATH)
		{
			++st.failed;
			return;
		}
		std::vector<Entry> v = List(from);
		bool hasDll = false;
		for (size_t i = 0; i < v.size(); ++i)
			if (!v[i].isDir && IsGameDll(v[i].name))
				hasDll = true;
		if (hasDll)
		{
			MoveDllFolder(from, GamePath(PACK), to, true, st);
			return;
		}

		for (size_t i = 0; i < v.size(); ++i)
		{
			const Str &name = v[i].name;
			if (name[0] == '.')
				continue;
			Str src = from + "\\" + name;
			Str dst = to + "\\" + name;
			if (v[i].isDir)
			{
				MakeDir(dst);
				CopyTree(src, dst, st);
				continue;
			}
			// Full UI overrides also go in UI\ (last mod wins)
			int *counter = NULL;
			if (_stricmp(name.c_str(), "InGame.lua") == 0)
				counter = &st.inGame;
			else if (_stricmp(name.c_str(), "CityView.lua") == 0)
				counter = &st.cityView;
			else if (_stricmp(name.c_str(), "LeaderHeadRoot.lua") == 0)
				counter = &st.leader;
			if (counter)
			{
				++*counter;
				if (!Copy(src, PackPath("UI\\" + name)))
					++st.failed;
			}
			for (size_t k = 0; k < st.banned.size(); ++k)
				if (_stricmp(name.c_str(), (st.banned[k] + ".xml").c_str()) == 0)
				{
					dst = to + "\\" + name.substr(0, name.size() - 4) + "_RENAMED" + name.substr(name.size() - 4);
					break;
				}
			if (!Copy(src, dst))
				++st.failed;
		}
	}

	// 0 = failure, else 1000 + 100*InGame + 10*CityView + LeaderHeadRoot (each 0-2)
	int CopyMod(Str name, const Str &id, const Str &version, const Str &banned)
	{
		Str src = FindModFolder(id, version);
		if (src.empty())
		{
			Log("Mod folder not found: " + name);
			return 0;
		}
		for (size_t i = 0; i < name.size(); ++i)
			if (strchr("\\/:*?\"<>|", name[i]))
				name[i] = '_';

		CopyState st;
		st.inGame = st.cityView = st.leader = st.failed = 0;
		for (size_t a = 0, b; (b = banned.find('|', a)) != Str::npos; a = b + 1)
			st.banned.push_back(banned.substr(a, b - a));

		Str folderVersion = version;
		for (size_t i = 0; i < folderVersion.size(); ++i)
			if (strchr("\\/:*?\"<>|", folderVersion[i]))
				folderVersion[i] = '_';
		Str dst = PackPath("Mods\\" + name + " (v " + folderVersion + ")");
		if (!MakeDir(dst))
			return 0;
		CopyTree(src, dst, st);
		Log("Copied " + name);
		if (st.failed)
			return 0;
		return 1000 + 100 * (st.inGame > 2 ? 2 : st.inGame) + 10 * (st.cityView > 2 ? 2 : st.cityView) + (st.leader > 2 ? 2 : st.leader);
	}

	bool AddAddin(const Str &uiFile, const Str &addin)
	{
		Str path = PackPath("UI\\" + uiFile);
		if (!Exists(path))
		{
			Log("UI file missing: " + uiFile);
			return false;
		}
		// Leading newline in case the file does not end with one
		return WriteText(path, ("\nContextPtr:LoadNewContext(\"" + addin + "\")").c_str(), false);
	}

	// Removes one file from the finished pack; rel is relative to MP_MODSPACK
	bool DeletePackFile(const Str &rel)
	{
		if (rel.empty() || rel.find("..") != Str::npos)
			return false;
		Str path = PackPath(rel);
		SetFileAttributesA(path.c_str(), FILE_ATTRIBUTE_NORMAL);
		bool ok = DeleteFileA(path.c_str()) != 0;
		Log((ok ? "Deleted " : "Could not delete ") + rel);
		return ok;
	}

	// Same rule DeletePackFile uses, for the other Lua-supplied file names
	bool SafeRel(const Str &rel)
	{
		return !rel.empty() && rel.find("..") == Str::npos;
	}

	// Lua bindings (called as Game.X(...), so arguments start at 1)
	Str Arg(lua_State *L, int i)
	{
		const char *s = lua_tostring(L, i);
		return s ? Str(s) : Str();
	}
	int lDeleteMPMP(lua_State *L)
	{
		lua_pushboolean(L, DeletePack());
		return 1;
	}
	int lCreateMPMP(lua_State *L)
	{
		lua_pushboolean(L, CreatePack());
		return 1;
	}
	int lDeleteFileMPMP(lua_State *L)
	{
		lua_pushboolean(L, DeletePackFile(Arg(L, 1)));
		return 1;
	}
	int lWriteMPMP(lua_State *L)
	{
		const char *text = lua_tostring(L, 2);
		bool ok = text && SafeRel(Arg(L, 1)) && WriteText(PackPath("Override\\" + Arg(L, 1)), text, lua_toboolean(L, 3) != 0);
		lua_pushboolean(L, ok);
		return 1;
	}
	int lCopyModDataToMPMP(lua_State *L)
	{
		lua_pushinteger(L, CopyMod(Arg(L, 1), Arg(L, 2), Arg(L, 3), Arg(L, 4)));
		return 1;
	}
	int lAddUIAddinToMPMP(lua_State *L)
	{
		lua_pushboolean(L, SafeRel(Arg(L, 1)) && AddAddin(Arg(L, 1), Arg(L, 2)));
		return 1;
	}

	// An exception (e.g. out of memory in this 32-bit process) must not unwind into Lua
	template <lua_CFunction F>
	int Guarded(lua_State *L)
	{
		try
		{
			return F(L);
		}
		catch (const std::exception &)
		{
			if (F == lCopyModDataToMPMP)
				lua_pushinteger(L, 0);
			else
				lua_pushboolean(L, 0);
			return 1;
		}
	}
}

void MPMP::RegisterLua(lua_State *L)
{
#define MPMP_METHOD(n)            \
	lua_pushcclosure(L, Guarded<l##n>, 0); \
	lua_setfield(L, -2, #n)
	MPMP_METHOD(DeleteMPMP);
	MPMP_METHOD(CreateMPMP);
	MPMP_METHOD(WriteMPMP);
	MPMP_METHOD(CopyModDataToMPMP);
	MPMP_METHOD(AddUIAddinToMPMP);
	MPMP_METHOD(DeleteFileMPMP);
#undef MPMP_METHOD
}