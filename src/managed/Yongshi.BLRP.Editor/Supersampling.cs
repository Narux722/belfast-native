using Native;
using UnityEngine;
using UnityEngine.Experimental.Rendering;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
using Config = UnityEngine.Rendering.Universal.UniversalRenderPipelineOverrideGlobalConfig;

/// <summary>
/// Drawing the 3D at more than 100 % of the window and shrinking it: the best antialiasing there is. The studio
/// changed Unity's pipeline so that the scale lowers only the 3D and not the interface, and that left no room to
/// raise it: the textures are always asked for at the size of the window, and the image came out cropped. Here they
/// are asked for at the size they need, and shrunk before the interface is drawn.
///
/// The assembly has this name because the pipeline and the studio's code open their internals to one called so (their
/// editor tools, which don't come with the game).
/// </summary>
public static class Supersampling
{
    /// <summary>The size this camera's textures are asked for.</summary>
    [Patch("unity.renderpipelines.universal.runtime", "UnityEngine.Rendering.Universal.UniversalRenderPipeline", "SetReferenceSize", 1)]
    public static void ReferenceSize(ref CameraData c)
    {
        if (!Config.DisableRenderScaleForOverlayCamera || c.isSceneViewCamera)
        {
            RTHandles.SetReferenceSize(c.cameraTargetDescriptor.width, c.cameraTargetDescriptor.height);
            return;
        }
        RTHandles.ResetReferenceSize(Mathf.Max(c.pixelWidth, c.cameraTargetDescriptor.width), Mathf.Max(c.pixelHeight, c.cameraTargetDescriptor.height));
    }

    /// <summary>
    /// The shaders find their point in the screen textures (shadows, depth, reflections) by dividing by
    /// _ScreenParams: it is the size of those textures, which without this would be the window's.
    /// </summary>
    [Before("unity.renderpipelines.universal.runtime", "UnityEngine.Rendering.Universal.ScriptableRenderer", "SetCameraMatrices", 4)]
    public static void ScreenParams(CommandBuffer cmd, ref CameraData c, bool inverse, bool flipped)
    {
        if (c.cameraTargetDescriptor.width <= c.pixelWidth) return;
        float width = c.cameraTargetDescriptor.width, height = c.cameraTargetDescriptor.height;
        cmd.SetGlobalVector(ShaderPropertyId.screenParams, new Vector4(width, height, 1 + 1 / width, 1 + 1 / height));
    }

    /// <summary>
    /// The interface's first camera receives the image of the 3D at the size of the window. Up to 100 % this is what
    /// the original did; above it, the texture is swapped for one of the right size.
    /// </summary>
    [Patch("unity.renderpipelines.universal.runtime", "UnityEngine.Rendering.Universal.UniversalRenderer", "CreateCameraRenderTargetForOverlayCamera", 5)]
    public static bool OverlayTarget(UniversalRenderer self, CommandBuffer cmd, ScriptableRenderContext context, RenderTextureDescriptor color, RenderTextureDescriptor target, ref CameraData c)
    {
        if (!Config.DisableRenderScaleForOverlayCamera || !UniversalRenderer.isFirstOverlayCamera) return false;
        UniversalAdditionalCameraData data;
        c.baseCamera.TryGetComponent(out data);
        var below = (UniversalRenderer)data.scriptableRenderer;
        var image = below.m_ColorBufferSystem.PeekBackBuffer();
        if (image == null || image.rt == null) return false;
        var props = image.rtHandleProperties;
        RTHandle resized;
        if (props.currentRenderTargetSize.x > c.pixelWidth)
        {
            // both of the swap chain become the size of the window; the large one stays alive for this frame
            below.m_ColorBufferSystem.SetCameraSettings(color, FilterMode.Bilinear);
            resized = below.m_ColorBufferSystem.GetFrontBuffer(cmd);
            Blitter.BlitCameraTexture(cmd, image, resized, RenderBufferLoadAction.DontCare, RenderBufferStoreAction.Store, Blitter.GetBlitMaterial(TextureXR.dimension), 1);
            below.m_ColorBufferSystem.Swap();
            var depth = target;
            depth.useMipMap = depth.autoGenerateMips = depth.bindMS = false;
            depth.graphicsFormat = GraphicsFormat.None;
            depth.depthStencilFormat = GraphicsFormat.D24_UNorm_S8_UInt;
            depth.msaaSamples = 1;
            if (Config.FixDepthBufferBits) depth.depthBufferBits = 24;
            UniversalRenderer.ReAllocateIfNeeded(ref below.m_CameraDepthAttachment, depth, FilterMode.Point, TextureWrapMode.Clamp, false, 1, 0f, "_CameraDepthAttachment");
            below.m_ActiveCameraDepthAttachment = below.m_CameraDepthAttachment;
            CoreUtils.SetRenderTarget(cmd, resized, below.m_CameraDepthAttachment, ClearFlag.DepthStencil);
            return false;
        }
        if (props.currentViewportSize == props.currentRenderTargetSize) return false;
        resized = below.m_ColorBufferSystem.GetFrontBuffer(cmd);
        resized.ClearCustomHandleProperties();
        image.SetCustomHandleProperties(in props);
        Blitter.BlitCameraTexture(cmd, image, resized, RenderBufferLoadAction.DontCare, RenderBufferStoreAction.Store, Blitter.GetBlitMaterial(TextureXR.dimension), 1);
        below.m_ColorBufferSystem.Swap();
        below.m_ColorBufferSystem.ClearCustomHandleProperties();
        return false;
    }
}
