// The vulkan-1.dll of a PC with one graphics card, for the launcher to ask: where the tests run there may be none.
.assembly extern mscorlib { .ver 4:0:0:0 }
.assembly 'vulkan-1' { }
.module 'vulkan-1.dll'
.corflags 0x00000000
.vtfixup [3] int64 fromunmanaged at Table
.data Table = int64(0)[3]

.method public static int32 vkCreateInstance(native int info, native int allocator, native int made) cil managed
{
    .vtentry 1 : 1
    .export [1] as vkCreateInstance
    ldarg.2
    ldc.i4.1
    conv.i
    stind.i
    ldc.i4.0
    ret
}

.method public static int32 vkEnumeratePhysicalDevices(native int made, native int count, native int devices) cil managed
{
    .vtentry 1 : 2
    .export [2] as vkEnumeratePhysicalDevices
    ldarg.1
    ldc.i4.1 // the cards
    stind.i4
    ldc.i4.0
    ret
}

.method public static void vkDestroyInstance(native int made, native int allocator) cil managed
{
    .vtentry 1 : 3
    .export [3] as vkDestroyInstance
    ret
}
