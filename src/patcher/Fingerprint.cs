// The fingerprint of one of the game's methods: its code, with the names of what it uses and without token numbers, plus
// whatever the compiler split into classes apart (iterators, lambdas).
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using Mono.Cecil;
using Mono.Cecil.Cil;

static class Fingerprint
{
    public static string Of(MethodDefinition m)
    {
        var s = new StringBuilder();
        Add(m, s, new HashSet<string>());
        // the compiler numbers what it generates: a number that shifts isn't a change
        var text = Regex.Replace(s.ToString(), @"(>\w__(?:\w+\|)?|DisplayClass)\d+(?:_\d+)?", "$1");
        return Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text)))[..16].ToLower();
    }

    static void Add(MethodDefinition m, StringBuilder s, HashSet<string> seen)
    {
        if (!seen.Add(m.FullName)) return;
        s.Append(m.FullName).Append('\n');
        if (!m.HasBody) { s.Append("no body ").Append(m.ImplAttributes).Append('\n'); return; }
        var generated = new List<MethodDefinition>();
        foreach (var v in m.Body.Variables) s.Append(v.VariableType.FullName).Append(';');
        foreach (var i in m.Body.Instructions)
        {
            s.Append(i.OpCode.Name).Append(' ').Append(i.Operand switch
            {
                Instruction a => "@" + m.Body.Instructions.IndexOf(a),
                Instruction[] a => string.Join(",", a.Select(x => "@" + m.Body.Instructions.IndexOf(x))),
                VariableDefinition v => "v" + v.Index,
                ParameterDefinition p => "a" + p.Sequence,
                MemberReference r => r.FullName,
                null => "",
                var x => x.ToString(),
            }).Append('\n');
            if (i.Operand is MethodReference q && (q.Name.StartsWith('<') || q.DeclaringType.Name.StartsWith('<')) && q.DeclaringType.Scope == m.DeclaringType.Scope && q.Resolve() is { } d)
            {
                generated.Add(d);
                if (d.IsConstructor) generated.AddRange(d.DeclaringType.Methods.Where(x => x.Name == "MoveNext"));
            }
        }
        foreach (var e in m.Body.ExceptionHandlers) s.Append(e.HandlerType).Append(' ').Append(e.CatchType?.FullName).Append('\n');
        foreach (var g in generated) Add(g, s, seen);
    }
}
