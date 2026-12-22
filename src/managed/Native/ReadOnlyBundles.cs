using System;
using UnityEngine;
using YongShi.BundleWizardRuntime;

namespace Native
{
    /// <summary>
    /// The game only reads the converted bundles. On a phone it can delete those of a room or a video to make space,
    /// and empty the folder from the debug menu; here they can't be downloaded again, so it neither deletes nor
    /// downloads.
    /// </summary>
    public static class ReadOnlyBundles
    {
        static void Note(string what) { Debug.Log("[native] bundles are neither deleted nor downloaded: " + what); }

        [Patch("azurlane.hotfix", "HotfixHelper", "DeleteFileByShortPathArr", 2)]
        public static void DeleteMany(string group, string[] files) { Note(group + ", " + files.Length); }

        [Patch("Assembly-CSharp", "YongShi.BundleWizardRuntime.DownloadMgr", "DelFile", 1)]
        public static void DeleteFromGroup(DownloadMgr self, string[] files) { Note(files.Length + " of a group"); }

        [Patch("Assembly-CSharp", "YongShi.BundleWizardRuntime.BundleWizard", "DeleteCacheFiles", 0)]
        public static void DeleteAll(BundleWizard self) { Note("all of them"); }

        [Patch("Assembly-CSharp", "YongShi.BundleWizardRuntime.DownloadMgr", "UpdateD", 1)]
        public static void DownloadGroup(DownloadMgr self, Action<string, Action<bool>> ask) { Note("a group"); }

        [Patch("Assembly-CSharp", "YongShi.BundleWizardRuntime.DownloadMgr", "UpdateF", 2)]
        public static void Download(DownloadMgr self, string file, Action<Action, string> ask) { Note(file); }

        [Patch("Assembly-CSharp", "YongShi.BundleWizardRuntime.DownloadMgr", "UpdateBigF", 2)]
        public static void DownloadLarge(DownloadMgr self, string file, Action<Action, string> ask) { Note(file); }
    }
}
