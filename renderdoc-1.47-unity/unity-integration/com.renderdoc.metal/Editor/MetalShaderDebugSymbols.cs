#if UNITY_EDITOR_OSX
using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using UnityEditor;
using UnityEngine;
using UnityEngine.Rendering;

namespace RenderDocUnity
{
    // Unity 2022.3 has no native Metal debug pragma. Update only the imported in-memory Shader;
    // the user's source, asset path, GUID, material references and on-disk pragma stay intact.
    [InitializeOnLoad]
    public static class MetalShaderDebugSymbols
    {
        public const string Pragma = "enable_metal_debug_symbols";
        public static string Status { get; private set; }
        public static int EnabledShaders { get; private set; }
        private static bool applying;
        private static readonly Dictionary<string, string> Applied = new Dictionary<string, string>();
        private static readonly Regex Directive = new Regex(@"(?m)^[\t ]*#[\t ]*pragma[\t ]+enable_metal_debug_symbols\b[^\r\n]*", RegexOptions.Compiled);
        private static readonly Regex ShaderName = new Regex("\\bShader\\s+\"([^\"]+)\"", RegexOptions.Compiled);
        static MetalShaderDebugSymbols() { EditorApplication.delayCall += PrepareAll; }

        [DllImport("/usr/lib/libSystem.B.dylib")] private static extern IntPtr dlsym(IntPtr handle, string name);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] private delegate uint SetPolicy([MarshalAs(UnmanagedType.LPStr)] string name, uint enabled);

        // Preserve strings/newlines while masking both comment forms. A commented pragma is inert.
        public static string MaskComments(string source)
        {
            var text = source.ToCharArray(); bool block = false, line = false, quoted = false;
            for (int i = 0; i < text.Length; ++i)
            {
                char c = source[i], next = i + 1 < source.Length ? source[i + 1] : '\0';
                if (line) { if (c == '\r' || c == '\n') line = false; else text[i] = ' '; continue; }
                if (block)
                {
                    if (c == '*' && next == '/') { text[i] = text[i + 1] = ' '; ++i; block = false; }
                    else if (c != '\r' && c != '\n') text[i] = ' ';
                    continue;
                }
                if (quoted) { if (c == '\\') ++i; else if (c == '"') quoted = false; continue; }
                if (c == '"') { quoted = true; continue; }
                if (c == '/' && (next == '*' || next == '/'))
                { block = next == '*'; line = next == '/'; text[i] = text[i + 1] = ' '; ++i; }
            }
            return new string(text);
        }

        public static bool TryTransform(string original, out string transformed, out string name)
        {
            string clean = MaskComments(original); Match title = ShaderName.Match(clean);
            name = title.Success ? title.Groups[1].Value : "";
            var matches = Directive.Matches(clean);
            if (matches.Count == 0 || name.Length == 0) { transformed = original; return false; }
            var text = new StringBuilder(original);
            for (int i = matches.Count - 1; i >= 0; --i)
            {
                Match m = matches[i];
                text.Remove(m.Index, m.Length);
                // Unity's existing directive disables its HLSL optimisation before HLSLcc emits MSL.
                // The native bridge separately builds and embeds full Metal DWARF/LLVM debug metadata.
                text.Insert(m.Index, "#pragma enable_d3d11_debug_symbols // RenderDoc Metal symbols");
            }
            transformed = text.ToString(); return true;
        }

        [MenuItem("Tools/RenderDoc Metal/Prepare Shader Debug Symbols")]
        public static void PrepareAll()
        {
            if (applying || EditorApplication.isCompiling || SystemInfo.graphicsDeviceType != GraphicsDeviceType.Metal) return;
            applying = true;
            try
            {
                IntPtr symbol = dlsym(new IntPtr(-2), "RENDERDOC_Metal_SetShaderDebugSymbols");
                var policy = symbol == IntPtr.Zero ? null : Marshal.GetDelegateForFunctionPointer(symbol, typeof(SetPolicy)) as SetPolicy;
                if (policy != null) policy(null, 0); // Replace this Editor session's complete opt-in set.
                EnabledShaders = 0;
                foreach (string guid in AssetDatabase.FindAssets("t:Shader"))
                {
                    string path = AssetDatabase.GUIDToAssetPath(guid);
                    if (!path.EndsWith(".shader", StringComparison.OrdinalIgnoreCase) || !File.Exists(path)) continue;
                    string original = File.ReadAllText(path), transformed, name;
                    if (!TryTransform(original, out transformed, out name)) { Applied.Remove(path); continue; }
                    ++EnabledShaders;
                    if (policy == null) continue;
                    policy(name, 1);
                    string hash;
                    using (var sha = SHA256.Create()) hash = Convert.ToBase64String(sha.ComputeHash(Encoding.UTF8.GetBytes(original)));
                    string old;
                    Shader shader = AssetDatabase.LoadAssetAtPath<Shader>(path);
                    if (shader != null && (!Applied.TryGetValue(path, out old) || old != hash))
                    {
                        ShaderUtil.UpdateShaderAsset(shader, transformed, true);
                        Applied[path] = hash;
                    }
                }
                Status = EnabledShaders == 0 ? "No Shader opts into #pragma enable_metal_debug_symbols."
                    : policy == null ? "Metal symbols requested: restart the Editor with the v10 capture library. No native layer was hot-loaded."
                    : EnabledShaders + " Shader(s) enabled: full Metal symbols will be embedded in the next capture.";
                if (EnabledShaders > 0) Debug.Log("RenderDoc Metal: " + Status);
            }
            catch (Exception e) { Status = "Metal shader symbols: " + e.Message; Debug.LogException(e); }
            finally { applying = false; }
        }

        internal static void Imported() { EditorApplication.delayCall -= PrepareAll; EditorApplication.delayCall += PrepareAll; }
    }

    internal sealed class MetalShaderSymbolPostprocessor : AssetPostprocessor
    {
        private static void OnPostprocessAllAssets(string[] imported, string[] deleted, string[] moved, string[] oldPaths)
        {
            foreach (var paths in new[] { imported, deleted, moved, oldPaths })
                foreach (string path in paths)
                    if (path.EndsWith(".shader", StringComparison.OrdinalIgnoreCase) || path.EndsWith(".hlsl", StringComparison.OrdinalIgnoreCase) || path.EndsWith(".cginc", StringComparison.OrdinalIgnoreCase))
                    { MetalShaderDebugSymbols.Imported(); return; }
        }
    }
}
#endif
