// Gate Run's Vulkan renderer. The game owns a regular FIFO swap chain and
// never opens or exports a shared image. The optional ReShade layer handles
// capture independently. One graphics submission can be in flight.
UINT gameQueueLength() { return 1; } // Graphics fence, not a DXGI queue.

class Display {
    static constexpr VkFormat color=VK_FORMAT_B8G8R8A8_UNORM;
    HANDLE timer=nullptr;
    Clock::time_point deadline{};
    std::ofstream log;
    VkInstance instance{};
    VkSurfaceKHR surface{};
    VkPhysicalDevice physical{};
    VkDevice device{};
    VkQueue queue{};
    uint32_t family=0;
    VkCommandPool commands{};
    VkSemaphore acquired{};
    VkFence completed{};
    VkBuffer constants{};
    VkDeviceMemory memory{};
    void* mapped=nullptr;
    VkDescriptorSetLayout bindings{};
    VkDescriptorPool pool{};
    VkDescriptorSet scene{};
    VkRenderPass pass{};
    VkPipelineLayout layout{};
    VkShaderModule vs{},ps{};
    VkPipeline pipeline{};
    VkSwapchainKHR swap{};
    VkExtent2D extent{};

    struct Image {
        VkImageView view{};
        VkFramebuffer target{};
        VkCommandBuffer draw{};
        // A graphics fence alone cannot prove that presentation consumed
        // the wait semaphore. Reuse it only after reacquiring this image.
        VkSemaphore ready{};
    };
    std::vector<Image> images;

    void require(VkResult result,const std::source_location& loc=std::source_location::current()) {
        if (result==VK_SUCCESS) return;
        if (log.is_open()) log<<"VkResult="<<int(result)<<" in "<<loc.function_name()<<" line "<<loc.line()<<'\n';
        throw result;
    }

    void createDevice(HWND window) {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName="Gate Run";
        app.apiVersion=VK_API_VERSION_1_2;
        const char* platform[]={VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
        VkInstanceCreateInfo create{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        create.pApplicationInfo=&app;
        create.enabledExtensionCount=2;
        create.ppEnabledExtensionNames=platform;
        require(vkCreateInstance(&create,nullptr,&instance));
        VkWin32SurfaceCreateInfoKHR win{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        win.hwnd=window;
        win.hinstance=GetModuleHandleW(nullptr);
        require(vkCreateWin32SurfaceKHR(instance,&win,nullptr,&surface));

        uint32_t count=0;
        require(vkEnumeratePhysicalDevices(instance,&count,nullptr));
        std::vector<VkPhysicalDevice> adapters(count);
        require(vkEnumeratePhysicalDevices(instance,&count,adapters.data()));
        for (auto gpu:adapters) {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(gpu,&props);
            if (log.is_open()) log<<"Adapter "<<props.deviceName<<" Vulkan "<<VK_API_VERSION_MAJOR(props.apiVersion)
                                  <<'.'<<VK_API_VERSION_MINOR(props.apiVersion)<<'\n';
            if (props.apiVersion<VK_API_VERSION_1_2 || props.vendorID!=0x10de) continue;
            vkGetPhysicalDeviceQueueFamilyProperties(gpu,&count,nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            vkGetPhysicalDeviceQueueFamilyProperties(gpu,&count,families.data());
            for (uint32_t i=0;i<count;++i) {
                VkBool32 present=VK_FALSE;
                require(vkGetPhysicalDeviceSurfaceSupportKHR(gpu,i,surface,&present));
                if (present && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) {
                    family=i;
                    physical=gpu;
                    if (log.is_open()) log<<"Selected "<<props.deviceName<<'\n';
                    break;
                }
            }
            if (physical) break;
        }
        if (!physical) require(VK_ERROR_INCOMPATIBLE_DRIVER);
        require(vkGetPhysicalDeviceSurfaceFormatsKHR(physical,surface,&count,nullptr));
        std::vector<VkSurfaceFormatKHR> formats(count);
        require(vkGetPhysicalDeviceSurfaceFormatsKHR(physical,surface,&count,formats.data()));
        if (std::none_of(formats.begin(),formats.end(),[](VkSurfaceFormatKHR f) {
            return f.format==color && f.colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        })) require(VK_ERROR_FORMAT_NOT_SUPPORTED);

        // Expose the standard Win32 interop features to layers. Vulkan 1.2
        // includes the base external memory, semaphore and allocation APIs.
        VkPhysicalDeviceTimelineSemaphoreFeatures timeline{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES};
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        features.pNext=&timeline;
        vkGetPhysicalDeviceFeatures2(physical,&features);
        if (log.is_open()) log<<"Selected family "<<family<<" timeline="<<timeline.timelineSemaphore<<'\n';
        const float priority=1.f;
        VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        q.queueFamilyIndex=family;
        q.queueCount=1;
        q.pQueuePriorities=&priority;
        const char* extensions[]={
            VK_KHR_SWAPCHAIN_EXTENSION_NAME,
            VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME,
            VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME
        };
        VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        info.pNext=&timeline;
        info.queueCreateInfoCount=1;
        info.pQueueCreateInfos=&q;
        info.enabledExtensionCount=3;
        info.ppEnabledExtensionNames=extensions;
        require(vkCreateDevice(physical,&info,nullptr,&device));
        vkGetDeviceQueue(device,family,0,&queue);

        VkCommandPoolCreateInfo cmd{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        cmd.queueFamilyIndex=family;
        require(vkCreateCommandPool(device,&cmd,nullptr,&commands));
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        require(vkCreateSemaphore(device,&semaphore,nullptr,&acquired));
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fence.flags=VK_FENCE_CREATE_SIGNALED_BIT;
        require(vkCreateFence(device,&fence,nullptr,&completed));
    }

    void createConstants() {
        VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        buffer.size=sizeof(Frame);
        buffer.usage=VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        require(vkCreateBuffer(device,&buffer,nullptr,&constants));
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device,constants,&req);
        VkPhysicalDeviceMemoryProperties types{};
        vkGetPhysicalDeviceMemoryProperties(physical,&types);
        constexpr auto host=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize=req.size;
        uint32_t& index=alloc.memoryTypeIndex;
        for (;index<types.memoryTypeCount;++index)
            if ((req.memoryTypeBits & (1u<<index)) &&
                (types.memoryTypes[index].propertyFlags & host)==host) break;
        if (index==types.memoryTypeCount) require(VK_ERROR_FEATURE_NOT_PRESENT);
        require(vkAllocateMemory(device,&alloc,nullptr,&memory));
        require(vkBindBufferMemory(device,constants,memory,0));
        require(vkMapMemory(device,memory,0,sizeof(Frame),0,&mapped));

        const VkDescriptorSetLayoutBinding binding{0,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        set.bindingCount=1;
        set.pBindings=&binding;
        require(vkCreateDescriptorSetLayout(device,&set,nullptr,&bindings));
        const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1};
        VkDescriptorPoolCreateInfo desc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        desc.maxSets=1;
        desc.poolSizeCount=1;
        desc.pPoolSizes=&size;
        require(vkCreateDescriptorPool(device,&desc,nullptr,&pool));
        VkDescriptorSetAllocateInfo one{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        one.descriptorPool=pool;
        one.descriptorSetCount=1;
        one.pSetLayouts=&bindings;
        require(vkAllocateDescriptorSets(device,&one,&scene));
        const VkDescriptorBufferInfo range{constants,0,sizeof(Frame)};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet=scene;
        write.descriptorCount=1;
        write.descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo=&range;
        vkUpdateDescriptorSets(device,1,&write,0,nullptr);
    }

    void createPipeline() {
        VkAttachmentDescription attachment{};
        attachment.format=color;
        attachment.samples=VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.finalLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        const VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount=1;
        subpass.pColorAttachments=&ref;
        VkSubpassDependency dependency{};
        dependency.srcSubpass=VK_SUBPASS_EXTERNAL;
        dependency.srcStageMask=dependency.dstStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        render.attachmentCount=render.subpassCount=render.dependencyCount=1;
        render.pAttachments=&attachment;
        render.pSubpasses=&subpass;
        render.pDependencies=&dependency;
        require(vkCreateRenderPass(device,&render,nullptr,&pass));

        VkPipelineLayoutCreateInfo params{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        params.setLayoutCount=1;
        params.pSetLayouts=&bindings;
        require(vkCreatePipelineLayout(device,&params,nullptr,&layout));
        VkShaderModuleCreateInfo code{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        code.pCode=gateVertex;
        code.codeSize=sizeof(gateVertex);
        require(vkCreateShaderModule(device,&code,nullptr,&vs));
        code.pCode=gatePixel;
        code.codeSize=sizeof(gatePixel);
        require(vkCreateShaderModule(device,&code,nullptr,&ps));
        const VkPipelineShaderStageCreateInfo stages[]={
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_VERTEX_BIT,vs,"vs",nullptr},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_FRAGMENT_BIT,ps,"ps",nullptr}
        };
        VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount=viewport.scissorCount=1;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.lineWidth=1.f;
        VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        samples.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState output{};
        output.colorWriteMask=0xf;
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount=1;
        blend.pAttachments=&output;
        const VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount=2;
        dynamic.pDynamicStates=states;
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount=2;
        info.pStages=stages;
        info.pVertexInputState=&vertex;
        info.pInputAssemblyState=&assembly;
        info.pViewportState=&viewport;
        info.pRasterizationState=&raster;
        info.pMultisampleState=&samples;
        info.pColorBlendState=&blend;
        info.pDynamicState=&dynamic;
        info.layout=layout;
        info.renderPass=pass;
        require(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&info,nullptr,&pipeline));
    }

    void record(Image& image,VkImage source) {
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        require(vkCreateSemaphore(device,&semaphore,nullptr,&image.ready));
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image=source;
        view.viewType=VK_IMAGE_VIEW_TYPE_2D;
        view.format=color;
        view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        require(vkCreateImageView(device,&view,nullptr,&image.view));
        VkFramebufferCreateInfo target{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        target.renderPass=pass;
        target.attachmentCount=target.layers=1;
        target.pAttachments=&image.view;
        target.width=extent.width;
        target.height=extent.height;
        require(vkCreateFramebuffer(device,&target,nullptr,&image.target));
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool=commands;
        alloc.commandBufferCount=1;
        alloc.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        require(vkAllocateCommandBuffers(device,&alloc,&image.draw));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        require(vkBeginCommandBuffer(image.draw,&begin));
        VkRenderPassBeginInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        render.renderPass=pass;
        render.framebuffer=image.target;
        render.renderArea.extent=extent;
        vkCmdBeginRenderPass(image.draw,&render,VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(image.draw,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
        vkCmdBindDescriptorSets(image.draw,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,0,1,&scene,0,nullptr);
        // The shared vertex shader emits Direct3D clip coordinates.
        const VkViewport vp{0,float(extent.height),float(extent.width),-float(extent.height),0,1};
        vkCmdSetViewport(image.draw,0,1,&vp);
        vkCmdSetScissor(image.draw,0,1,&render.renderArea);
        vkCmdDraw(image.draw,3,1,0,0);
        vkCmdEndRenderPass(image.draw);
        require(vkEndCommandBuffer(image.draw));
    }

    void releaseImages() {
        for (auto& i:images) {
            if (i.draw) vkFreeCommandBuffers(device,commands,1,&i.draw);
            vkDestroyFramebuffer(device,i.target,nullptr);
            vkDestroyImageView(device,i.view,nullptr);
            vkDestroySemaphore(device,i.ready,nullptr);
        }
        images.clear();
        if (swap) vkDestroySwapchainKHR(device,swap,nullptr);
        swap=VK_NULL_HANDLE;
    }

    bool resize(uint32_t w,uint32_t h) {
        VkSurfaceCapabilitiesKHR caps{};
        require(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical,surface,&caps));
        if (caps.currentExtent.width!=UINT32_MAX &&
            (caps.currentExtent.width!=w || caps.currentExtent.height!=h)) return false;
        VkSwapchainCreateInfoKHR desc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        desc.surface=surface;
        desc.minImageCount=std::max(2u,caps.minImageCount);
        desc.imageFormat=color;
        desc.imageColorSpace=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        desc.imageExtent={w,h};
        desc.imageArrayLayers=1;
        desc.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if ((caps.supportedUsageFlags & desc.imageUsage)!=desc.imageUsage ||
            (caps.maxImageCount && desc.minImageCount>caps.maxImageCount) ||
            !(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)) require(VK_ERROR_FEATURE_NOT_PRESENT);
        desc.preTransform=caps.currentTransform;
        desc.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        desc.presentMode=VK_PRESENT_MODE_FIFO_KHR;
        if (mailbox) {
            uint32_t modes=0;
            require(vkGetPhysicalDeviceSurfacePresentModesKHR(physical,surface,&modes,nullptr));
            std::vector<VkPresentModeKHR> list(modes);
            require(vkGetPhysicalDeviceSurfacePresentModesKHR(physical,surface,&modes,list.data()));
            if (std::find(list.begin(),list.end(),VK_PRESENT_MODE_MAILBOX_KHR)==list.end() ||
                (caps.maxImageCount && caps.maxImageCount<3)) require(VK_ERROR_FEATURE_NOT_PRESENT);
            desc.presentMode=VK_PRESENT_MODE_MAILBOX_KHR;
            desc.minImageCount=std::max(desc.minImageCount,3u);
        }
        desc.clipped=VK_TRUE;
        desc.oldSwapchain=swap;
        require(vkDeviceWaitIdle(device));
        VkSwapchainKHR next{};
        require(vkCreateSwapchainKHR(device,&desc,nullptr,&next));
        releaseImages();
        swap=next;
        extent=desc.imageExtent;
        uint32_t count=0;
        require(vkGetSwapchainImagesKHR(device,swap,&count,nullptr));
        std::vector<VkImage> buffers(count);
        require(vkGetSwapchainImagesKHR(device,swap,&count,buffers.data()));
        if (log.is_open()) {
            if (mailbox) log<<"MAILBOX cap="<<mailboxFps<<' ';
            else log<<"FIFO ";
            log<<w<<"x"<<h<<" BGRA8 buffers="<<count<<'\n';
        }
        images.resize(count);
        for (uint32_t i=0;i<count;++i) record(images[i],buffers[i]);
        return true;
    }

    Display()=default;
public:
    explicit Display(HWND window) : Display() {
        if (automatic) {
            log.open("game-vulkan.log");
            log<<std::unitbuf<<"Gate Run Vulkan 1.2\n";
        }
        createDevice(window);
        createConstants();
        createPipeline();
        if (mailbox) {
            timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_MODIFY_STATE|SYNCHRONIZE);
            if (!timer) throw std::runtime_error("Game timer unavailable");
        }
    }
    Display(const Display&)=delete;
    Display& operator=(const Display&)=delete;
    ~Display() {
        if (timer) CloseHandle(timer);
        if (device) {
            vkDeviceWaitIdle(device);
            releaseImages();
            vkDestroyPipeline(device,pipeline,nullptr);
            vkDestroyShaderModule(device,ps,nullptr);
            vkDestroyShaderModule(device,vs,nullptr);
            vkDestroyRenderPass(device,pass,nullptr);
            vkDestroyPipelineLayout(device,layout,nullptr);
            vkDestroyDescriptorPool(device,pool,nullptr);
            vkDestroyDescriptorSetLayout(device,bindings,nullptr);
            if (mapped) vkUnmapMemory(device,memory);
            vkDestroyBuffer(device,constants,nullptr);
            vkFreeMemory(device,memory,nullptr);
            vkDestroyFence(device,completed,nullptr);
            vkDestroySemaphore(device,acquired,nullptr);
            vkDestroyCommandPool(device,commands,nullptr);
            vkDestroyDevice(device,nullptr);
        }
        if (surface) vkDestroySurfaceKHR(instance,surface,nullptr);
        if (instance) vkDestroyInstance(instance,nullptr);
    }

    // Pace MAILBOX before simulation. Both
    // capture methods see identical game pacing and the same QPC marker.
    void pace() {
        const auto now=Clock::now();
        const auto interval=std::chrono::nanoseconds((1000000000+mailboxFps/2)/mailboxFps);
        if (deadline+interval<now) deadline=now;
        if (deadline>now) {
            LARGE_INTEGER due{};
            due.QuadPart=-std::max<LONGLONG>(1,std::chrono::duration_cast<std::chrono::nanoseconds>(deadline-now).count()/100);
            if (!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE) || WaitForSingleObject(timer,100)!=WAIT_OBJECT_0)
                throw std::runtime_error("Game frame pacing failed");
        }
        deadline+=interval;
    }

    void draw(Frame frame,UINT w,UINT h) {
        if ((extent.width!=w || extent.height!=h) && !resize(w,h)) { Sleep(1); return; }
        require(vkWaitForFences(device,1,&completed,VK_TRUE,UINT64_MAX));
        uint32_t index=0;
        const auto status=vkAcquireNextImageKHR(device,swap,100000000,acquired,VK_NULL_HANDLE,&index);
        if (status==VK_TIMEOUT || status==VK_NOT_READY) return;
        if (status==VK_ERROR_OUT_OF_DATE_KHR) { extent={}; return; }
        if (status!=VK_SUBOPTIMAL_KHR) require(status);
        frame.width=float(w);
        frame.height=float(h);
        if (measuring) frame.marker=sequence=sequence%65535+1;
        std::memcpy(mapped,&frame,sizeof(frame));

        auto& image=images[index];
        const VkPipelineStageFlags stage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.waitSemaphoreCount=submit.commandBufferCount=submit.signalSemaphoreCount=1;
        submit.pWaitSemaphores=&acquired;
        submit.pWaitDstStageMask=&stage;
        submit.pCommandBuffers=&image.draw;
        submit.pSignalSemaphores=&image.ready;
        require(vkResetFences(device,1,&completed));
        require(vkQueueSubmit(queue,1,&submit,completed));

        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.waitSemaphoreCount=present.swapchainCount=1;
        present.pWaitSemaphores=&image.ready;
        present.pSwapchains=&swap;
        present.pImageIndices=&index;
        if (measuring) {
            LARGE_INTEGER tick{};
            QueryPerformanceCounter(&tick);
            presented[sequence]=tick.QuadPart;
        }
        const auto result=vkQueuePresentKHR(queue,&present);
        if (result==VK_ERROR_OUT_OF_DATE_KHR) extent={};
        else if (result!=VK_SUBOPTIMAL_KHR) require(result);
    }
};
