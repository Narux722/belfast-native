// That every DLL finds in the folder all the types and members it names: what Windows lacks shows here, and not on
// reaching that line while playing.
using Mono.Cecil;
using Mono.Cecil.Cil;

/// <summary>The assemblies of some folders and nothing else, read into memory: it leaves no file open.</summary>
class AssemblyFolder : BaseAssemblyResolver
{
    public readonly Dictionary<string, string> Files;
    readonly Dictionary<string, AssemblyDefinition> opened = new(StringComparer.OrdinalIgnoreCase);
    public AssemblyFolder(params string[] folders)
    {
        Files = folders.SelectMany(c => Directory.GetFiles(c, "*.dll")).GroupBy(f => Path.GetFileNameWithoutExtension(f), StringComparer.OrdinalIgnoreCase)
            .ToDictionary(g => g.Key, g => g.First(), StringComparer.OrdinalIgnoreCase);
    }
    public AssemblyDefinition Open(string n) => opened.TryGetValue(n, out var a) ? a
        : opened[n] = AssemblyDefinition.ReadAssembly(Files[n], new ReaderParameters { AssemblyResolver = this, InMemory = true });
    public override AssemblyDefinition Resolve(AssemblyNameReference n) => Files.ContainsKey(n.Name) ? Open(n.Name) : throw new AssemblyResolutionException(n);
}

static class References
{
    /// <summary>typeof(X).GetField("y") when X has no "y": the compiler doesn't see what is reached by name.</summary>
    public static IEnumerable<string> ByName(ModuleDefinition mod)
    {
        foreach (var m in mod.GetTypes().SelectMany(t => t.Methods).Where(m => m.HasBody))
        {
            TypeReference of = null; string what = null;
            foreach (var i in m.Body.Instructions)
            {
                if (i.Operand is TypeReference t && i.OpCode == OpCodes.Ldtoken) { of = t; what = null; }
                else if (i.OpCode == OpCodes.Ldstr) what ??= (string)i.Operand;
                else if (i.Operand is MethodReference { DeclaringType.FullName: "System.Type", Name: "GetField" or "GetMethod" or "GetProperty" })
                {
                    var d = what == null ? null : of?.Resolve();
                    bool there = d == null;
                    for (; d != null && !there; d = d.BaseType?.Resolve()) there = d.Fields.Any(x => x.Name == what) || d.Methods.Any(x => x.Name == what) || d.Properties.Any(x => x.Name == what);
                    if (!there) yield return $"{of.FullName}.{what}, used by {m.DeclaringType.FullName}";
                    of = null;
                }
            }
        }
    }

    /// <summary>What is missing: "what" -> who names it.</summary>
    public static SortedDictionary<string, SortedSet<string>> Missing(string managed, IEnumerable<string> which)
    {
        var folder = new AssemblyFolder(managed);
        var missing = new SortedDictionary<string, SortedSet<string>>(StringComparer.Ordinal);
        foreach (var n in which)
        {
            var mod = folder.Resolve(new AssemblyNameReference(n, null)).MainModule;
            void Miss(string what) { if (!missing.TryGetValue(what, out var q)) missing[what] = q = new(); q.Add(n); }
            bool Has(TypeReference t)
            {
                if (t is ArrayType or GenericParameter or PointerType or ByReferenceType or FunctionPointerType) return true;
                t = t.GetElementType();
                try { if (t.Resolve() != null) return true; Miss($"type {t.Scope.Name}: {t.FullName}"); }
                catch (AssemblyResolutionException) { Miss($"assembly {t.Scope.Name}"); }
                return false;
            }
            foreach (var t in mod.GetTypeReferences()) Has(t);
            foreach (var m in mod.GetMemberReferences())
            {
                if (m.DeclaringType is ArrayType || !Has(m.DeclaringType)) continue;
                try { if (m.Resolve() == null) Miss($"member {m.DeclaringType.GetElementType().Scope.Name}: {m.FullName}"); }
                catch (AssemblyResolutionException e) { Miss($"assembly {e.AssemblyReference.Name}"); }
            }
        }
        return missing;
    }
}
