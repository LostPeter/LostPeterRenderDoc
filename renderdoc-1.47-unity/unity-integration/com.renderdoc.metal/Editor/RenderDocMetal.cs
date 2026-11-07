#if UNITY_EDITOR_OSX
using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Reflection;
using System.Text;
using UnityEditor;
using UnityEditor.SceneManagement;
using UnityEngine;
using UnityEngine.Rendering;

namespace RenderDocUnity
{
    public sealed class MetalCapture : EditorWindow
    {
        [Serializable] private sealed class Settings { public string environmentRoot; }
        [Serializable] private sealed class CaptureResult { public string capture, graphicsAPI, utc, output; }
        private string root;
        private string status = "";
        private string lastCapture;
        private string captureOutput = "Presented image";
        public static string LastCompletedCapture { get; private set; }
        private uint initialCount;
        private double deadline;

        [MenuItem("Tools/RenderDoc Metal/Capture Window")]
        public static void ShowCaptureWindow() { GetWindow<MetalCapture>("RenderDoc Metal"); }

        private void OnEnable()
        {
            root = Environment.GetEnvironmentVariable("RENDERDOC_UNITY_ROOT");
            string settings = Path.Combine(ProjectRoot, "ProjectSettings/RenderDocUnity.json");
            if (String.IsNullOrEmpty(root) && File.Exists(settings))
                root = JsonUtility.FromJson<Settings>(File.ReadAllText(settings)).environmentRoot;
        }

        private static string ProjectRoot { get { return Directory.GetParent(Application.dataPath).FullName; } }
        private string LibraryPath { get { return Environment.GetEnvironmentVariable("RENDERDOC_UNITY_LIBRARY") ??
            Path.Combine(root ?? "", "build/macos-arm64-symbols-release/lib/librenderdoc.dylib"); } }

        private void OnGUI()
        {
            EditorGUILayout.HelpBox("Experimental native Metal capture. The Editor must start with the capture layer loaded before graphics initialisation.", MessageType.Info);
            root = EditorGUILayout.TextField("RenderDoc environment", root ?? "");
            EditorGUILayout.LabelField("Graphics API", SystemInfo.graphicsDeviceType.ToString());
            EditorGUILayout.LabelField("Capture output", captureOutput);
            IntPtr api;
            string error;
            bool loaded = Api.TryGet(LibraryPath, out api, out error);
            EditorGUILayout.HelpBox(loaded ? "RenderDoc API is loaded from the selected environment." : error,
                loaded ? MessageType.Info : MessageType.Warning);
            using (new EditorGUI.DisabledScope(EditorApplication.isPlayingOrWillChangePlaymode))
                if (GUILayout.Button("Restart Editor with RenderDoc Metal")) Restart();
            using (new EditorGUI.DisabledScope(!loaded || SystemInfo.graphicsDeviceType != GraphicsDeviceType.Metal || deadline != 0))
                if (GUILayout.Button("Capture next Metal frame")) Capture();
            if (!String.IsNullOrEmpty(MetalShaderDebugSymbols.Status)) EditorGUILayout.HelpBox(MetalShaderDebugSymbols.Status, MessageType.Info);
            if (!String.IsNullOrEmpty(status)) EditorGUILayout.HelpBox(status, MessageType.None);
            using (new EditorGUI.DisabledScope(String.IsNullOrEmpty(lastCapture)))
                if (GUILayout.Button("Open capture in RenderDoc Unity")) OpenCapture();
        }

        private static string Quote(string value) { return "\"" + value.Replace("\\", "\\\\").Replace("\"", "\\\"") + "\""; }

        [MenuItem("Tools/RenderDoc Metal/Restart Editor and capture one frame")]
        public static void RestartAndCapture() { GetWindow<MetalCapture>("RenderDoc Metal").Restart(true); }
        [MenuItem("Tools/RenderDoc Metal/Restart Editor and capture one frame", true)]
        private static bool CanRestart() { return !EditorApplication.isPlayingOrWillChangePlaymode; }

        private static double autoCaptureAfter;
        public static void CaptureOnceFromCommandLine()
        {
            Type gameView = typeof(Editor).Assembly.GetType("UnityEditor.GameView");
            if (gameView != null) GetWindow(gameView).Focus();
            EditorApplication.QueuePlayerLoopUpdate();
            autoCaptureAfter = EditorApplication.timeSinceStartup + 3;
            EditorApplication.update -= AutoCapture;
            EditorApplication.update += AutoCapture;
        }
        private static void AutoCapture()
        {
            if (EditorApplication.isCompiling || EditorApplication.isUpdating || EditorApplication.timeSinceStartup < autoCaptureAfter) return;
            EditorApplication.update -= AutoCapture;
            RequestCapture();
        }

        private void Restart(bool captureOnStart = false)
        {
            if (EditorApplication.isPlayingOrWillChangePlaymode) { status = "Exit Play Mode before restarting the Editor."; return; }
            string launcher = Path.Combine(root ?? "", "scripts/launch-unity-metal.py");
            if (!File.Exists(launcher) || !File.Exists(LibraryPath))
            {
                status = "Select the renderdoc-1.47-unity environment containing a built Release.";
                return;
            }
            if (!EditorSceneManager.SaveCurrentModifiedScenesIfUserWantsTo()) return;
            AssetDatabase.SaveAssets();
            File.WriteAllText(Path.Combine(ProjectRoot, "ProjectSettings/RenderDocUnity.json"),
                JsonUtility.ToJson(new Settings { environmentRoot = root }, true));
            var start = new ProcessStartInfo("/usr/bin/python3",
                Quote(launcher) + " --project " + Quote(ProjectRoot) + " --editor " +
                Quote(EditorApplication.applicationPath) + " --wait-pid " + Process.GetCurrentProcess().Id + (captureOnStart ? " --capture-on-start" : ""));
            start.UseShellExecute = false;
            Process.Start(start);
            EditorApplication.Exit(0);
        }

        [MenuItem("Tools/RenderDoc Metal/Capture next Metal frame")]
        public static void RequestCapture() { GetWindow<MetalCapture>("RenderDoc Metal").Capture(); }

        private void Capture()
        {
            if (deadline != 0) return;
            IntPtr api; string error;
            if (!Api.TryGet(LibraryPath, out api, out error)) { status = error; return; }
            LastCompletedCapture = null;
            MetalShaderDebugSymbols.PrepareAll();
            initialCount = Api.Function<Api.GetCount>(api, 13)();
            // Focus Game View and request an Editor frame even when Play mode is paused.
            Type gameView = typeof(Editor).Assembly.GetType("UnityEditor.GameView");
            if (gameView != null)
            {
                EditorWindow view = GetWindow(gameView); view.Focus();
                // Unity 2022.3 PlayModeView owns the Game View RT. This reflection is
                // version-scoped; if unavailable we retain the normal presented image.
                for (Type type = gameView; type != null; type = type.BaseType)
                {
                    FieldInfo field = type.GetField("m_TargetTexture", BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.DeclaredOnly);
                    if (field == null) continue;
                    RenderTexture target = field.GetValue(view) as RenderTexture;
                    if (target != null && target.IsCreated() && Api.SetOutput(target.GetNativeTexturePtr()))
                        captureOutput = "Game View " + target.width + "x" + target.height;
                    break;
                }
            }
            Api.Function<Api.Trigger>(api, 15)();
            EditorApplication.QueuePlayerLoopUpdate();
            SceneView.RepaintAll();
            deadline = EditorApplication.timeSinceStartup + 30;
            status = "Waiting for the next presented Metal frame...";
            EditorApplication.update += PollCapture;
        }

        private void PollCapture()
        {
            IntPtr api; string error;
            if (Api.TryGet(LibraryPath, out api, out error) && Api.Function<Api.GetCount>(api, 13)() > initialCount)
            {
                uint size = 0; ulong timestamp;
                var get = Api.Function<Api.GetCapture>(api, 14);
                get(initialCount, IntPtr.Zero, ref size, out timestamp);
                IntPtr path = Marshal.AllocHGlobal((int)size);
                try
                {
                    if (get(initialCount, path, ref size, out timestamp) != 0)
                        lastCapture = Marshal.PtrToStringAnsi(path);
                }
                finally { Marshal.FreeHGlobal(path); }
                if (File.Exists(lastCapture))
                {
                    LastCompletedCapture = lastCapture;
                    string result = Environment.GetEnvironmentVariable("RENDERDOC_UNITY_CAPTURE_REPORT");
                    string environment = Environment.GetEnvironmentVariable("RENDERDOC_UNITY_ROOT");
                    if (!String.IsNullOrEmpty(result) && !String.IsNullOrEmpty(environment) &&
                        Path.GetFullPath(result).StartsWith(Path.GetFullPath(Path.Combine(environment, "runtime")) + Path.DirectorySeparatorChar, StringComparison.Ordinal))
                        File.WriteAllText(result, JsonUtility.ToJson(new CaptureResult { capture = lastCapture,
                            graphicsAPI = SystemInfo.graphicsDeviceType.ToString(), utc = DateTime.UtcNow.ToString("o"), output = captureOutput }, true));
                }
                status = File.Exists(lastCapture) ? "Capture saved: " + lastCapture : "Capture notification did not contain a readable file.";
                StopPolling();
            }
            else if (EditorApplication.timeSinceStartup > deadline)
            {
                status = "No capture completed. Check the native Metal log for unsupported API calls; API loading alone is not capture support.";
                StopPolling();
            }
            if (deadline != 0)
            {
                // Edit Mode and paused views also need the next output commit to
                // complete the requested GPU frame interval.
                EditorApplication.QueuePlayerLoopUpdate();
                Type gameView = typeof(Editor).Assembly.GetType("UnityEditor.GameView");
                if (gameView != null) GetWindow(gameView).Repaint();
            }
            Repaint();
        }

        private void StopPolling() { EditorApplication.update -= PollCapture; deadline = 0; }
        private void OnDisable() { StopPolling(); }
        private void OpenCapture()
        {
            var start = new ProcessStartInfo("/bin/bash", Quote(Path.Combine(root, "open-renderdoc.command")) + " " + Quote(lastCapture));
            start.UseShellExecute = false;
            Process.Start(start);
        }

        private static class Api
        {
            [StructLayout(LayoutKind.Sequential)] private struct DlInfo
            { public IntPtr filename, baseAddress, symbolName, symbolAddress; }
            [DllImport("/usr/lib/libSystem.B.dylib")] private static extern IntPtr dlsym(IntPtr handle, string symbol);
            [DllImport("/usr/lib/libSystem.B.dylib")] private static extern int dladdr(IntPtr address, out DlInfo info);
            [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate int GetApi(int version, out IntPtr api);
            [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate uint SetOutputTexture(IntPtr texture);
            internal static bool SetOutput(IntPtr texture)
            {
                if (texture == IntPtr.Zero) return false;
                IntPtr address = dlsym(new IntPtr(-2), "RENDERDOC_Metal_SetCaptureOutputTexture");
                return address != IntPtr.Zero && (Marshal.GetDelegateForFunctionPointer(address, typeof(SetOutputTexture)) as SetOutputTexture)(texture) != 0;
            }
            [UnmanagedFunctionPointer(CallingConvention.Cdecl)] internal delegate uint GetCount();
            [UnmanagedFunctionPointer(CallingConvention.Cdecl)] internal delegate void Trigger();
            [UnmanagedFunctionPointer(CallingConvention.Cdecl)] internal delegate uint GetCapture(uint index, IntPtr path, ref uint length, out ulong timestamp);

            // Stable RENDERDOC_API_1_6_0 prefix, from this environment's renderdoc_app.h.
            internal static T Function<T>(IntPtr api, int slot) where T : class
            { return Marshal.GetDelegateForFunctionPointer(Marshal.ReadIntPtr(api, slot * IntPtr.Size), typeof(T)) as T; }

            private static string cachedLibrary;
            private static IntPtr cachedApi;
            internal static bool TryGet(string expectedLibrary, out IntPtr api, out string error)
            {
                if (cachedApi != IntPtr.Zero && cachedLibrary == expectedLibrary)
                { api = cachedApi; error = ""; return true; }
                api = IntPtr.Zero;
                IntPtr symbol = dlsym(new IntPtr(-2), "RENDERDOC_GetAPI"); // RTLD_DEFAULT: do not load into an already initialised device.
                if (symbol == IntPtr.Zero) { error = "Capture layer is not preloaded. Restart using this window or open-unity-metal.command."; return false; }
                DlInfo info;
                if (dladdr(symbol, out info) == 0 || Path.GetFullPath(Marshal.PtrToStringAnsi(info.filename)) != Path.GetFullPath(expectedLibrary))
                { error = "A different RenderDoc library is loaded. Restart with the selected Unity environment."; return false; }
                var get = Marshal.GetDelegateForFunctionPointer(symbol, typeof(GetApi)) as GetApi;
                if (get(10600, out api) == 0 || api == IntPtr.Zero) { error = "RENDERDOC_API_1_6_0 is unavailable."; return false; }
                cachedApi = api; cachedLibrary = expectedLibrary;
                error = "";
                return true;
            }
        }
    }
}
#endif
