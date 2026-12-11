// War Photographer: dev tool. Registers new resource files and rebuilds already-registered ones from the command
// line, so FBX models, materials and prefabs can be imported without the Workbench UI.
// A brand-new FBX still pops one "as Model / as Animation" question; answer it once.
//
// Building runs in the background after RegisterResourceFile / RebuildResourceFile return. Exiting straight away cut
// imports short: an FBX came out with some meshes, no meshes or no bones depending on how far it had got, and only the
// first new PNG of a run got its .edds. So each file is handled one at a time: start the build, wait until its output
// is in the resource database (.xob for .fbx, .anm for .txa, .edds for images), then sleep a settle time (Sleep lets
// Workbench keep building) before the next file.
//
// Usage:
//   ArmaReforgerWorkbenchSteamDiag.exe -gproj <addon.gproj> -addonsDir <game addons> -wbModule=ResourceManager
//     -plugin=WP_RegisterResourcesPlugin -wpFiles="C:/abs/a.emat;C:/abs/b.fbx" [-wpSettleMs=8000] [-wpWaitMs=60000]
//   -wpSettleMs  time to let each file finish building after its output appears (default 8000 ms)
//   -wpWaitMs    longest wait for a file's output to appear before calling it failed (default 60000 ms)
// Exits Workbench when done (exit code 0 = all registered, 1 = something failed).

[WorkbenchPluginAttribute("WP Register Resources", "Register and build resource files given on the command line", "", "", {"ResourceManager"})]
class WP_RegisterResourcesPlugin : WorkbenchPlugin
{
	protected static const int DEFAULT_SETTLE_MS = 8000;
	protected static const int DEFAULT_WAIT_MS = 60000;
	protected static const int POLL_MS = 250;

	//------------------------------------------------------------------------------------------------
	override void RunCommandline()
	{
		ResourceManager rm = Workbench.GetModule(ResourceManager);
		string fileList;
		if (!rm.GetCmdLine("-wpFiles", fileList))
		{
			Print("[WarPhotographer] -wpFiles missing", LogLevel.ERROR);
			Workbench.Exit(1);
			return;
		}

		int settleMs = ReadIntArg(rm, "-wpSettleMs", DEFAULT_SETTLE_MS);
		int waitMs = ReadIntArg(rm, "-wpWaitMs", DEFAULT_WAIT_MS);

		array<string> files = {};
		fileList.Split(";", files, true);

		int failed;
		foreach (string file : files)
		{
			if (!BuildOne(rm, file, settleMs, waitMs))
				failed++;
		}

		if (failed > 0)
		{
			Print(string.Format("[WarPhotographer] Done: %1 of %2 failed", failed, files.Count()), LogLevel.ERROR);
			Workbench.Exit(1);
		}
		else
		{
			Print(string.Format("[WarPhotographer] Done: %1 files built", files.Count()), LogLevel.NORMAL);
			Workbench.Exit(0);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Registers a new file or rebuilds a registered one, then waits until the build has had time to finish.
	protected bool BuildOne(ResourceManager rm, string file, int settleMs, int waitMs)
	{
		MetaFile meta = rm.GetMetaFile(file);
		if (meta)
		{
			meta.Release();
			rm.RebuildResourceFile(file, "PC", false);
			Print("[WarPhotographer] Rebuilding " + file, LogLevel.NORMAL);
		}
		else if (rm.RegisterResourceFile(file, true))
		{
			Print("[WarPhotographer] Registering " + file, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] Failed to register " + file, LogLevel.ERROR);
			return false;
		}

		string output = OutputOf(file);
		int waited;
		while (!rm.WaitForFile(output, POLL_MS))
		{
			Sleep(POLL_MS);
			waited += 2 * POLL_MS;
			if (waited >= waitMs)
			{
				Print(string.Format("[WarPhotographer] Gave up after %1 ms waiting for %2", waited, output), LogLevel.ERROR);
				return false;
			}
		}

		Sleep(settleMs);
		Print(string.Format("[WarPhotographer] Built %1 (output after %2 ms, then %3 ms to settle)", file, waited, settleMs), LogLevel.NORMAL);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! The runtime resource a source file builds into: .fbx -> .xob, .txa -> .anm, image -> .edds, anything else is its
	//! own resource.
	protected string OutputOf(string file)
	{
		string ext;
		string stem = FilePath.StripExtension(file, ext);
		ext.ToLower();
		if (ext.StartsWith("."))
			ext = ext.Substring(1, ext.Length() - 1);
		if (ext == "fbx")
			return stem + ".xob";
		if (ext == "txa")
			return stem + ".anm";
		if (ext == "png" || ext == "tga" || ext == "tif" || ext == "tiff" || ext == "dds")
			return stem + ".edds";
		return file;
	}

	//------------------------------------------------------------------------------------------------
	protected int ReadIntArg(ResourceManager rm, string name, int fallback)
	{
		string value;
		if (!rm.GetCmdLine(name, value) || value.IsEmpty())
			return fallback;
		return value.ToInt(fallback);
	}
}
