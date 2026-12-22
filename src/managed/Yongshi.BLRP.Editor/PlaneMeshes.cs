using System.Collections.Generic;
using System.Runtime.CompilerServices;
using BLHX.Rendering;
using Native;
using UnityEngine;
using UnityEngine.Rendering;

[assembly: InternalsVisibleTo("yongshi.blrp.runtime")]   // the patch is called from there, with types that are internal to it

/// <summary>
/// The flat grids that terrain and water are drawn with. The game built them at the moment of drawing them and
/// dropped them a tenth of a second after their last use; Unity copies their indices to the graphics card without
/// waiting for them to arrive before drawing (Vulkan's validation layer says so), and that first draw could read
/// whatever was there. There are seven: they are built once, when the game opens, and stay.
/// </summary>
public static class PlaneMeshes
{
    static readonly Dictionary<int, PlaneMeshRef> made = new Dictionary<int, PlaneMeshRef>();   // the key is the hash the game already compares them by

    /// <summary>Every frame, before the game asks for anything to draw: the first time, on the title screen.</summary>
    [Before("yongshi.blrp.runtime", "BLHX.Rendering.ResourcePool", "SetCacheAvailable", 0)]
    public static void Prepare()
    {
        if (made.Count > 0) return;
        for (int sides = 1; sides <= PlaneMeshDescriptor.PlaneMeshMaxResolution; sides *= 2) Get(new PlaneMeshDescriptor(1f, sides));
        var _ = BLHX.Rendering.CommandBufferExtensions.fullscreenMesh;   // the full-screen one, otherwise built when the island draws its first skin
    }

    [Patch("yongshi.blrp.runtime", "BLHX.Rendering.PlaneMeshRef", "GetTemporary", 1)]
    internal static PlaneMeshRef Get(PlaneMeshDescriptor which)
    {
        PlaneMeshRef m;
        if (made.TryGetValue(which.GetHashCode(), out m) && m.IsValid()) return m;
        IResourceRef<PlaneMeshDescriptor> fresh = new PlaneMeshRef();
        fresh.AllocateInternal(ref which);
        return made[which.GetHashCode()] = (PlaneMeshRef)fresh;
    }

    // The flat water builds its own, of one square. These are its two methods, with no change but the mesh.

    [Patch("yongshi.blrp.runtime", "BLHX.Rendering.PlanerWaterRenderer", "OnEnable", 0)]
    internal static void Water(PlanerWaterRenderer self)
    {
        if (!self.Mat || self.water) return;
        var existing = self.transform.Find(PlanerWaterRenderer.RenderName);
        if (existing) self.water = existing.gameObject;
        if (self.water) return;
        self.water = new GameObject(PlanerWaterRenderer.RenderName) { hideFlags = HideFlags.HideAndDontSave };
        self.water.transform.SetParent(self.transform, false);
        self.transform.localScale = Vector3.one;
        self.meshRef = Get(new PlaneMeshDescriptor(1f, 1));
        self.water.AddComponent<MeshFilter>().sharedMesh = self.meshRef.temporary;
        self.water.AddComponent<MeshRenderer>().sharedMaterial = self.Mat;
        self.water.transform.localScale = Vector3.one * self.size;
    }

    [Patch("yongshi.blrp.runtime", "BLHX.Rendering.PlanerWaterRenderer", "OnDisable", 0)]
    internal static void NoWater(PlanerWaterRenderer self) { CoreUtils.Destroy(self.water); }   // the mesh is everybody's
}
