/* q2q_vk8_test (2026-12-08, front gb7): the system Vulkan path (System32 vulkan-1.dll) as Geekbench 7 uses it.
 * (1) Geekbench's GPU filter: storageBuffer8BitAccess && shaderInt8 (Vulkan 1.2 features) and
 *     storageBuffer16BitAccess && shaderInt16 -> "gb7_compatible".
 * (2) A compute shader with 8-bit SSBO loads/stores and int8 math (scripts/gen_q2q_vk8_spirv.py), 4096 invocations; every
 *     output byte and dword is checked against the CPU.
 * One JSON line per step on stdout; exit 0 only if the device is compatible and every value matches.
 * usage: q2q_vk8_test.exe [rounds]
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "q2q_vk8_spv.h"

#define N 4096
static PFN_vkGetInstanceProcAddr gipa;
static VkInstance inst;
static VkDevice dev;
#define IPA(n) ((PFN_##n)gipa(inst, #n))
#define DPA(n) ((PFN_##n)gdpa(dev, #n))

int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 3;
    HMODULE vk = LoadLibraryExW(L"vulkan-1.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    printf("{\"step\":\"load\",\"ok\":%d}\n", vk != NULL);
    if (!vk) return 10;
    gipa = (PFN_vkGetInstanceProcAddr)GetProcAddress(vk, "vkGetInstanceProcAddr");
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "q2q_vk8_test", 1, "q2q", 1, VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app };
    VkResult r = ((PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance"))(&ici, NULL, &inst);
    printf("{\"step\":\"instance\",\"result\":%d}\n", r);
    if (r) return 11;
    uint32_t n = 0;
    VkPhysicalDevice pds[8];
    n = 8;
    r = IPA(vkEnumeratePhysicalDevices)(inst, &n, pds);
    printf("{\"step\":\"devices\",\"result\":%d,\"count\":%u}\n", r, n);
    if (r || !n) return 12;
    VkPhysicalDevice pd = pds[0];
    VkPhysicalDeviceProperties props;
    IPA(vkGetPhysicalDeviceProperties)(pd, &props);
    VkPhysicalDeviceVulkan12Features f12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceVulkan11Features f11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12 };
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11 };
    IPA(vkGetPhysicalDeviceFeatures2)(pd, &f2);
    int compat = f12.storageBuffer8BitAccess && f12.shaderInt8 && f11.storageBuffer16BitAccess && f2.features.shaderInt16;
    printf("{\"step\":\"features\",\"name\":\"%s\",\"api\":\"%u.%u.%u\",\"type\":%d,\"storageBuffer8BitAccess\":%u,\"shaderInt8\":%u,"
           "\"storageBuffer16BitAccess\":%u,\"shaderInt16\":%u,\"shaderFloat16\":%u,\"gb7_compatible\":%d}\n",
           props.deviceName, VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion),
           VK_API_VERSION_PATCH(props.apiVersion), props.deviceType, f12.storageBuffer8BitAccess, f12.shaderInt8,
           f11.storageBuffer16BitAccess, f2.features.shaderInt16, f12.shaderFloat16, compat);
    fflush(stdout);
    if (!compat) return 13;

    /* device with only the features the shader needs */
    VkPhysicalDeviceVulkan12Features e12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    e12.storageBuffer8BitAccess = VK_TRUE; e12.shaderInt8 = VK_TRUE;
    VkPhysicalDeviceFeatures2 e2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &e12 };
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, 0, 1, &prio };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &e2, 0, 1, &qci };
    r = IPA(vkCreateDevice)(pd, &dci, NULL, &dev);
    printf("{\"step\":\"device_create\",\"result\":%d}\n", r);
    if (r) return 14;
    PFN_vkGetDeviceProcAddr gdpa = IPA(vkGetDeviceProcAddr);
    VkQueue q;
    DPA(vkGetDeviceQueue)(dev, 0, 0, &q);

    /* one host-visible coherent buffer per binding */
    VkPhysicalDeviceMemoryProperties mp;
    IPA(vkGetPhysicalDeviceMemoryProperties)(pd, &mp);
    VkDeviceSize sizes[3] = { N + 64, N + 64, 4 * N };
    VkBuffer buf[3]; VkDeviceMemory mem[3]; void *map[3];
    for (int k = 0; k < 3; k++) {
        VkBufferCreateInfo bci = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, sizes[k], VK_BUFFER_USAGE_STORAGE_BUFFER_BIT };
        r = DPA(vkCreateBuffer)(dev, &bci, NULL, &buf[k]);
        VkMemoryRequirements mr;
        DPA(vkGetBufferMemoryRequirements)(dev, buf[k], &mr);
        uint32_t t = 0;
        for (t = 0; t < mp.memoryTypeCount; t++)
            if ((mr.memoryTypeBits & (1u << t)) && (mp.memoryTypes[t].propertyFlags & 6) == 6) break;
        VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, mr.size, t };
        if (!r) r = DPA(vkAllocateMemory)(dev, &mai, NULL, &mem[k]);
        if (!r) r = DPA(vkBindBufferMemory)(dev, buf[k], mem[k], 0);
        if (!r) r = DPA(vkMapMemory)(dev, mem[k], 0, VK_WHOLE_SIZE, 0, &map[k]);
        if (r) { printf("{\"step\":\"buffer\",\"k\":%d,\"result\":%d}\n", k, r); return 15; }
    }
    VkDescriptorSetLayoutBinding lb[3];
    for (int k = 0; k < 3; k++) { lb[k] = (VkDescriptorSetLayoutBinding){ (uint32_t)k, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL }; }
    VkDescriptorSetLayoutCreateInfo dlci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 3, lb };
    VkDescriptorSetLayout dsl; r = DPA(vkCreateDescriptorSetLayout)(dev, &dlci, NULL, &dsl);
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &dsl };
    VkPipelineLayout pl; if (!r) r = DPA(vkCreatePipelineLayout)(dev, &plci, NULL, &pl);
    VkShaderModuleCreateInfo smci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof(q2q_vk8_spv), q2q_vk8_spv };
    VkShaderModule sm; if (!r) r = DPA(vkCreateShaderModule)(dev, &smci, NULL, &sm);
    VkComputePipelineCreateInfo cpci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
    cpci.stage = (VkPipelineShaderStageCreateInfo){ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main" };
    cpci.layout = pl;
    VkPipeline cp = VK_NULL_HANDLE;
    if (!r) r = DPA(vkCreateComputePipelines)(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &cp);
    printf("{\"step\":\"pipeline\",\"result\":%d}\n", r);
    fflush(stdout);
    if (r) return 16;
    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 1, &ps };
    VkDescriptorPool dp; r = DPA(vkCreateDescriptorPool)(dev, &dpci, NULL, &dp);
    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dp, 1, &dsl };
    VkDescriptorSet ds; if (!r) r = DPA(vkAllocateDescriptorSets)(dev, &dsai, &ds);
    VkDescriptorBufferInfo dbi[3]; VkWriteDescriptorSet w[3];
    for (int k = 0; k < 3; k++) {
        dbi[k] = (VkDescriptorBufferInfo){ buf[k], 0, VK_WHOLE_SIZE };
        w[k] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, (uint32_t)k, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &dbi[k] };
    }
    DPA(vkUpdateDescriptorSets)(dev, 3, w, 0, NULL);
    VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, 0 };
    VkCommandPool pool; if (!r) r = DPA(vkCreateCommandPool)(dev, &cpi, NULL, &pool);
    VkCommandBufferAllocateInfo cbai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
    VkCommandBuffer cb; if (!r) r = DPA(vkAllocateCommandBuffers)(dev, &cbai, &cb);
    if (r) { printf("{\"step\":\"setup\",\"result\":%d}\n", r); return 17; }
    int fails = 0;
    for (int round = 0; round < rounds; round++) {
        unsigned char *a = (unsigned char *)map[0], *b = (unsigned char *)map[1];
        unsigned int *c = (unsigned int *)map[2];
        unsigned seed = 0x1234567u + (unsigned)round * 7919u;
        for (int k = 0; k < N + 64; k++) { seed = seed * 1103515245u + 12345u; a[k] = (unsigned char)(seed >> 16); b[k] = 0xA5; }
        memset(c, 0xEE, 4 * N);
        VkCommandBufferBeginInfo cbbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        DPA(vkBeginCommandBuffer)(cb, &cbbi);
        DPA(vkCmdBindPipeline)(cb, VK_PIPELINE_BIND_POINT_COMPUTE, cp);
        DPA(vkCmdBindDescriptorSets)(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
        DPA(vkCmdDispatch)(cb, N / 64, 1, 1);
        VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
        DPA(vkCmdPipelineBarrier)(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
        DPA(vkEndCommandBuffer)(cb);
        VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cb };
        LARGE_INTEGER t0, t1, fq; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&t0);
        r = DPA(vkQueueSubmit)(q, 1, &si, VK_NULL_HANDLE);
        if (!r) r = DPA(vkQueueWaitIdle)(q);
        QueryPerformanceCounter(&t1);
        int bad8 = 0, bad32 = 0, first = -1;
        for (int k = 0; k < N; k++) {
            unsigned char z = (unsigned char)(a[k] * 3 + a[k + 1]);
            unsigned int want = (unsigned int)((int)(signed char)a[k] * 7) ^ ((unsigned int)z << 8);
            if (b[k] != z) { bad8++; if (first < 0) first = k; }
            if (c[k] != want) { bad32++; if (first < 0) first = k; }
        }
        for (int k = N; k < N + 64; k++) if (b[k] != 0xA5) bad8++;   /* nothing past the end */
        if (bad8 || bad32 || r) fails++;
        printf("{\"step\":\"dispatch\",\"round\":%d,\"result\":%d,\"ms\":%.3f,\"bad8\":%d,\"bad32\":%d,\"first_bad\":%d",
               round, r, 1000.0 * (t1.QuadPart - t0.QuadPart) / fq.QuadPart, bad8, bad32, first);
        if (first >= 0) printf(",\"at\":{\"a\":%u,\"a1\":%u,\"b\":%u,\"c\":\"%08x\"}", a[first], a[first + 1], b[first], c[first]);
        printf("}\n");
        fflush(stdout);
        DPA(vkResetCommandPool)(dev, pool, 0);
    }
    printf("{\"step\":\"result\",\"ok\":%d}\n", fails == 0);
    DPA(vkDeviceWaitIdle)(dev);
    return fails ? 20 : 0;
}
