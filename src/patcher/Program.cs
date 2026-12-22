// patcher <Managed folder> <fingerprints.json> <origin;origin...> [another assembly of ours...]: takes the DLLs from
// the origins (the first one that has it wins), applies the methods marked with [Patch], [Before] or [Shortcut],
// moves to Native.dll the engine types that don't exist on Windows, and leaves in Managed only the DLLs that change,
// named in lines "PATCHED <file>". It changes nothing else. One that was already the same isn't written again: the
// antivirus checks every new file whole.
//
// fingerprints.json keeps the fingerprint of the original code of every method that is touched. If a new version of
// the game changed that code, the build fails and says which: look at whether the patch still holds and, if it does,
// delete its line and build again. A new patch is written down by itself.
//
// The other orders, each explained where it is: --natives, --closure, --scripts, --verify, --unscramble.
using System.Text.Encodings.Web;
using System.Text.Json;
using Mono.Cecil;
using Mono.Cecil.Cil;

Console.OutputEncoding = new System.Text.UTF8Encoding(false);
if (args.Length < (args.FirstOrDefault() switch { "--scripts" => 2, "--unscramble" => 4, _ => 3 }))
{
    Console.Error.WriteLine("patcher <Managed folder> <fingerprints.json> <origin;origin...> [assembly...]\npatcher --natives <dll> <library>\n"
        + "patcher --closure <origin;origin...> <assembly>...\npatcher --scripts <Managed folder>\npatcher --verify <Managed folder> <missing.txt> <assembly>...\n"
        + "patcher --unscramble <azurlane.references.dll> <scrambled bundle> <output>");
    return 2;
}
if (args[0] == "--unscramble") return Unscramble.Run(args[1], args[2], args[3]);
if (args[0] == "--natives")
{
    // patcher --natives <dll> <library>: native entry point, name in C# and return type of every DllImport
    foreach (var t in AssemblyDefinition.ReadAssembly(args[1]).MainModule.GetTypes())
        foreach (var x in t.Methods.Where(x => x.HasPInvokeInfo && x.PInvokeInfo.Module.Name == args[2]))
            Console.WriteLine($"{x.PInvokeInfo.EntryPoint}\t{x.Name}\t{x.ReturnType.Name}");
    return 0;
}
if (args[0] == "--closure")
{
    // patcher --closure <origin;origin...> <assembly>...: those and every one needed to load them
    var c = new AssemblyFolder(args[1].Split(';'));
    var reached = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    var queue = new Queue<string>(args.Skip(2));
    while (queue.TryDequeue(out var n))
        if (c.Files.ContainsKey(n) && reached.Add(n))
            foreach (var r in c.Open(n).MainModule.AssemblyReferences) queue.Enqueue(r.Name);
    foreach (var n in reached) Console.WriteLine(Path.GetFileName(c.Files[n]));
    return 0;
}
if (args[0] == "--scripts")
{
    // patcher --scripts <Managed folder>: of the "assembly|namespace|class" lines it is given, the ones that aren't there
    var c = new AssemblyFolder(args[1]);
    foreach (var r in Console.In.ReadToEnd().Split('\n').Select(r => r.Trim()).Where(r => r.Length > 0))
    {
        var p = r.Split('|');
        string name = p[0].EndsWith(".dll") ? p[0][..^4] : p[0];
        if (!c.Files.ContainsKey(name) || c.Open(name).MainModule.GetType(p[1], p[2]) == null) Console.WriteLine(r);
    }
    return 0;
}
if (args[0] == "--verify")
{
    // patcher --verify <Managed folder> <missing.txt> <assembly>...: that those assemblies find everything they name.
    // missing.txt has the ones already looked at, that are missing and don't matter, with the reason ("what <TAB> why")
    var known = File.ReadAllLines(args[2]).Where(r => r.Contains('\t')).Select(r => r.Split('\t')[0]).ToHashSet();
    var missing = References.Missing(args[1], args.Skip(3));
    foreach (var (what, who) in missing.Where(f => !known.Contains(f.Key))) Console.WriteLine($"MISSING {what} <- {string.Join(", ", who)}");
    foreach (var s in known.Where(s => !missing.ContainsKey(s))) Console.WriteLine($"no longer missing (take it off the list): {s}");
    Console.WriteLine($"{args.Length - 3} assemblies verified; {missing.Count} missing references, {missing.Count(f => !known.Contains(f.Key))} not looked at");
    return missing.Keys.All(known.Contains) ? 0 : 1;
}
string managed = Path.GetFullPath(args[0]);
string list = args[1];
var fingerprints = new SortedDictionary<string, string>(StringComparer.Ordinal);
var origins = new AssemblyFolder(args[2].Split(';'));
var native = origins.Open("Native");
// our assemblies with patches: Native and the ones named after the origins (Sound...)
var ours = new List<AssemblyDefinition> { native };
ours.AddRange(args.Skip(3).Select(origins.Open));
var changed = new Dictionary<string, AssemblyDefinition>(StringComparer.OrdinalIgnoreCase);
AssemblyDefinition Change(string n) => changed[n] = origins.Open(n);

var lost = ours.SelectMany(p => References.ByName(p.MainModule)).ToList();
if (lost.Count > 0)
{
    foreach (var x in lost) Console.Error.WriteLine($"the game no longer has {x}");
    return 1;
}
int done = 0;
// the ones that replace go first: one that runs before has to stay in front of the replacement, not be lost with the original
var patches = (from t in ours.SelectMany(p => p.MainModule.GetTypes()) from m in t.Methods from a in m.CustomAttributes
               let kind = a.AttributeType.Name where kind is "PatchAttribute" or "BeforeAttribute" or "ShortcutAttribute"
               orderby kind == "PatchAttribute" ? 0 : 1 select (m, a, kind)).ToList();
var replaced = new Dictionary<MethodDefinition, MethodDefinition>();
foreach (var (m, a, kind) in patches)
{
    string an = (string)a.ConstructorArguments[0].Value, tn = (string)a.ConstructorArguments[1].Value, mn = (string)a.ConstructorArguments[2].Value;
    int n = (int)a.ConstructorArguments[3].Value;
    var asm = Change(an);
    var t = asm.MainModule.GetType(tn) ?? throw new Exception($"there is no {an}:{tn}");
    var found = t.Methods.Where(x => x.Name == mn && x.Parameters.Count == n && x.Parameters.Count + (x.IsStatic ? 0 : 1) == m.Parameters.Count
        && x.Parameters.Select(p => p.ParameterType.FullName).SequenceEqual(m.Parameters.Skip(x.IsStatic ? 0 : 1).Select(p => p.ParameterType.FullName))).ToList();
    if (found.Count != 1) throw new Exception($"{tn}.{mn}/{n}: {found.Count} matches");
    var v = found[0];
    fingerprints.TryAdd($"{an}: {v.FullName}", Fingerprint.Of(v));  // before touching it for the first time
    Instruction Argument(ILProcessor il, int i) => il.Create(OpCodes.Ldarg, i == 0 && !v.IsStatic ? v.Body.ThisParameter : v.Parameters[i - (v.IsStatic ? 0 : 1)]);
    if (kind != "BeforeAttribute" && m.ReturnType.FullName != v.ReturnType.FullName) throw new Exception($"{tn}.{mn}/{n}: it returns {v.ReturnType.FullName} and ours {m.ReturnType.FullName}");
    if (kind != "PatchAttribute")
    {
        var p = v.Body.GetILProcessor(); var first = v.Body.Instructions[0];
        for (int i = 0; i < m.Parameters.Count; i++) p.InsertBefore(first, Argument(p, i));
        p.InsertBefore(first, p.Create(OpCodes.Call, asm.MainModule.ImportReference(m)));
        if (kind == "ShortcutAttribute")
        {
            // what ours returns is the answer, unless it is null: then the original runs
            var original = p.Create(OpCodes.Pop);
            p.InsertBefore(first, p.Create(OpCodes.Dup));
            p.InsertBefore(first, p.Create(OpCodes.Brfalse, original));
            p.InsertBefore(first, p.Create(OpCodes.Ret));
            p.InsertBefore(first, original);
        }
        Console.WriteLine($"  before {an}: {tn}.{mn}/{n}");
        done++;
        continue;
    }
    if (replaced.TryGetValue(v, out var other)) throw new Exception($"{tn}.{mn}/{n}: both {other.DeclaringType.Name}.{other.Name} and {m.DeclaringType.Name}.{m.Name} replace it");
    replaced[v] = m;
    if (v.HasPInvokeInfo) { v.PInvokeInfo = null; v.IsPInvokeImpl = false; }  // a native entry point becomes a method
    v.ImplAttributes = MethodImplAttributes.IL | MethodImplAttributes.Managed;
    v.Body = new MethodBody(v) { InitLocals = true };
    var body = v.Body.GetILProcessor();
    for (int i = 0; i < m.Parameters.Count; i++) body.Append(Argument(body, i));
    body.Append(body.Create(OpCodes.Call, asm.MainModule.ImportReference(m)));
    body.Append(body.Create(OpCodes.Ret));
    v.CustomAttributes.Clear();
    Console.WriteLine($"  {an}: {tn}.{mn}");
    done++;
}
// engine types that only exist on Android
var moved = native.MainModule.Types.Where(t => t.Namespace == "UnityEngine").Select(t => t.FullName).ToHashSet();
var game = Change("Assembly-CSharp");
var reference = game.MainModule.AssemblyReferences.FirstOrDefault(r => r.Name == "Native");
if (reference == null) { reference = new AssemblyNameReference("Native", new Version(0, 0, 0, 0)); game.MainModule.AssemblyReferences.Add(reference); }
foreach (var r in game.MainModule.GetTypeReferences().Where(r => moved.Contains(r.FullName)).ToList()) { r.Scope = reference; Console.WriteLine($"  {r.FullName} -> Native"); }
var recorded = File.Exists(list) ? JsonSerializer.Deserialize<Dictionary<string, string>>(File.ReadAllText(list)) : new();
var different = fingerprints.Where(h => recorded.TryGetValue(h.Key, out var x) && x != h.Value).Select(h => h.Key).ToList();
if (different.Count > 0)
{
    foreach (var c in different) Console.Error.WriteLine($"CHANGED the original of {c}");
    Console.Error.WriteLine($"look at whether each patch still holds; if it does, delete its line of {list} and build again");
    return 1;
}
foreach (var h in fingerprints.Keys.Where(h => !recorded.ContainsKey(h))) Console.WriteLine($"  new fingerprint: {h}");
if (!fingerprints.SequenceEqual(recorded)) File.WriteAllText(list, JsonSerializer.Serialize(fingerprints, new JsonSerializerOptions { WriteIndented = true, Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping }).Replace("\r\n", "\n") + "\n");
int written = 0;
foreach (var (n, a) in changed)
{
    var output = new MemoryStream();
    a.Write(output);
    string target = Path.Combine(managed, Path.GetFileName(origins.Files[n]));
    Console.WriteLine("PATCHED " + Path.GetFileName(target));
    if (File.Exists(target) && File.ReadAllBytes(target).AsSpan().SequenceEqual(output.ToArray())) continue;
    // never over the one that is there: it can be the same file as the original, under another name
    File.WriteAllBytes(target + ".tmp", output.ToArray());
    File.Move(target + ".tmp", target, true);
    written++;
}
Console.WriteLine($"{done} patches in {changed.Count} DLLs, {written} different from the ones that were there");
return 0;
