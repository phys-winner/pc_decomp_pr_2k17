/* Present-thread recording, fence-delayed handoff, background conversion. Each capture owns
 * its allocations, so resize/surface destruction cannot recycle pixels still being exported. */
/* Index the physical image from an upright screenshot pixel. This is the
 * inverse of logicalCenter() in present_coord.glsl. */
static size_t screenshot_index(unsigned x, unsigned y, VkExtent2D image, VkSurfaceTransformFlagBitsKHR transform) {
    switch (transform) {
    case VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR:  return size_t(x)*image.width + (image.width-1-y);
    case VK_SURFACE_TRANSFORM_ROTATE_180_BIT_KHR: return size_t(image.height-1-y)*image.width + (image.width-1-x);
    case VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR: return size_t(image.height-1-x)*image.width + y;
    default: return size_t(y)*image.width + x;
    }
}
struct ScreenshotFrame {
    VkExtent2D extent{}; /* physical storage, w and h are the logical export size */
    uint32_t id, w, h; uint64_t generation, serial=0; std::atomic<bool> cancelled{false}; VkFormat format;
    VkColorSpaceKHR color_space=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkImage image=VK_NULL_HANDLE; VkImageView view=VK_NULL_HANDLE;
    VkBuffer buffer=VK_NULL_HANDLE; VkDeviceMemory imem=VK_NULL_HANDLE,bmem=VK_NULL_HANDLE;
    void *mapped=nullptr; bool coherent=false; size_t bytes=0;
    VkSurfaceTransformFlagBitsKHR transform=VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    std::atomic<int> presentation{0};
    ~ScreenshotFrame() { release(); }
    void release() {
        if(mapped)vk.vkUnmapMemory(gpu.device,bmem);
        if(view)vk.vkDestroyImageView(gpu.device,view,nullptr);
        if(image)vk.vkDestroyImage(gpu.device,image,nullptr);
        if(buffer)vk.vkDestroyBuffer(gpu.device,buffer,nullptr);
        if(imem)vk.vkFreeMemory(gpu.device,imem,nullptr);
        if(bmem)vk.vkFreeMemory(gpu.device,bmem,nullptr);
        mapped=nullptr;view=VK_NULL_HANDLE;image=VK_NULL_HANDLE;buffer=VK_NULL_HANDLE;
        imem=bmem=VK_NULL_HANDLE;
    }
    bool memory(VkMemoryRequirements req,bool host_visible,VkDeviceMemory *out) {
        VkPhysicalDeviceMemoryProperties props{};vk.vkGetPhysicalDeviceMemoryProperties(gpu.physical,&props);
        for(unsigned pass=0;pass<2;++pass)for(unsigned i=0;i<props.memoryTypeCount;++i) {
            auto flags=props.memoryTypes[i].propertyFlags;
            auto need=host_visible?VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT:VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            if(!(req.memoryTypeBits&(1u<<i)) || (flags&need)!=need ||
                (host_visible&&!pass&&!(flags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)))continue;
            VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};a.allocationSize=req.size;a.memoryTypeIndex=i;
            if(vk.vkAllocateMemory(gpu.device,&a,nullptr,out)!=VK_SUCCESS)continue;
            if(host_visible)coherent=(flags&VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)!=0;
            return true;
        }
        return false;
    }
    bool create() {
        unsigned bpp=format==VK_FORMAT_R16G16B16A16_SFLOAT?8:4;
        if(!w||!h||uint64_t(w)*h*bpp>128*1024*1024)return false;
        if(format!=VK_FORMAT_R8G8B8A8_UNORM&&format!=VK_FORMAT_R8G8B8A8_SRGB&&
           format!=VK_FORMAT_B8G8R8A8_UNORM&&format!=VK_FORMAT_B8G8R8A8_SRGB&&
           format!=VK_FORMAT_A2B10G10R10_UNORM_PACK32&&format!=VK_FORMAT_A2R10G10B10_UNORM_PACK32&&
           format!=VK_FORMAT_R16G16B16A16_SFLOAT)return false;
        bytes=size_t(w)*h*bpp;
        VkImageCreateInfo i{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};i.imageType=VK_IMAGE_TYPE_2D;i.format=format;
        i.extent={extent.width,extent.height,1};i.mipLevels=i.arrayLayers=1;i.samples=VK_SAMPLE_COUNT_1_BIT;i.tiling=VK_IMAGE_TILING_OPTIMAL;
        i.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if(vk.vkCreateImage(gpu.device,&i,nullptr,&image)!=VK_SUCCESS)return false;
        VkMemoryRequirements req;vk.vkGetImageMemoryRequirements(gpu.device,image,&req);
        if(!memory(req,false,&imem)||vk.vkBindImageMemory(gpu.device,image,imem,0)!=VK_SUCCESS)return false;
        VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};v.image=image;v.viewType=VK_IMAGE_VIEW_TYPE_2D;v.format=format;
        v.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        if(vk.vkCreateImageView(gpu.device,&v,nullptr,&view)!=VK_SUCCESS)return false;
        VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};b.size=bytes;b.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if(vk.vkCreateBuffer(gpu.device,&b,nullptr,&buffer)!=VK_SUCCESS)return false;
        vk.vkGetBufferMemoryRequirements(gpu.device,buffer,&req);
        return memory(req,true,&bmem)&&vk.vkBindBufferMemory(gpu.device,buffer,bmem,0)==VK_SUCCESS&&
            vk.vkMapMemory(gpu.device,bmem,0,VK_WHOLE_SIZE,0,&mapped)==VK_SUCCESS;
    }
    void finish() {
        if(cancelled.load()){fail();return;}
        /* The fence may complete before the present worker returns from WSI. */
        for(unsigned n=0;!presentation.load()&&n<2000;++n)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if(presentation.load()!=1){fail();return;}
        if(!coherent){VkMappedMemoryRange r{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};r.memory=bmem;r.size=VK_WHOLE_SIZE;
            if(vk.vkInvalidateMappedMemoryRanges(gpu.device,1,&r)!=VK_SUCCESS){fail();return;}}
        std::vector<uint8_t> pixels(size_t(w)*h*4);
        bool bgra=format==VK_FORMAT_B8G8R8A8_UNORM||format==VK_FORMAT_B8G8R8A8_SRGB;
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            size_t p=screenshot_index(x,y,extent,transform);
            auto *out=pixels.data()+(size_t(y)*w+x)*4;
            if(format==VK_FORMAT_A2B10G10R10_UNORM_PACK32||format==VK_FORMAT_A2R10G10B10_UNORM_PACK32){
                uint32_t word;memcpy(&word,(uint8_t*)mapped+p*4,4);
                out[0]=uint8_t(((word&1023)*255+511)/1023);out[1]=uint8_t((((word>>10)&1023)*255+511)/1023);
                out[2]=uint8_t((((word>>20)&1023)*255+511)/1023);
                if(format==VK_FORMAT_A2R10G10B10_UNORM_PACK32)std::swap(out[0],out[2]);
                if(color_space==VK_COLOR_SPACE_HDR10_ST2084_EXT){
                    float rgb[3]={float(word&1023)/1023,float((word>>10)&1023)/1023,float((word>>20)&1023)/1023};
                    if(format==VK_FORMAT_A2R10G10B10_UNORM_PACK32)std::swap(rgb[0],rgb[2]);
                    for(float &v:rgb){float p=std::pow(v,1.f/78.84375f);v=10000.f*std::pow(std::max(p-.8359375f,0.f)/(18.8515625f-18.6875f*p),1.f/.1593017578125f)/203.f;}
                    float linear[3]={1.6605f*rgb[0]-.5876f*rgb[1]-.0728f*rgb[2],-.1246f*rgb[0]+1.1329f*rgb[1]-.0083f*rgb[2],-.0182f*rgb[0]-.1006f*rgb[1]+1.1187f*rgb[2]};
                    for(unsigned c=0;c<3;++c){float v=std::max(0.f,linear[c]);v=v/(1+v);out[c]=uint8_t(std::pow(v,1.f/2.2f)*255+.5f);}
                }
            }else if(format==VK_FORMAT_R16G16B16A16_SFLOAT){
                for(unsigned c=0;c<3;++c){uint16_t h;memcpy(&h,(uint8_t*)mapped+p*8+c*2,2);
                    float x=std::ldexp(float(h&1023),-24);
                    if((h&0x7c00)!=0)x=std::ldexp(float(1024+(h&1023)),int((h>>10)&31)-25);
                    if((h&0x7c00)==0x7c00)x=(h&1023)?0.f:65504.f;
                    if(h&0x8000)x=0;
                    x=x/(1+x);out[c]=uint8_t(std::pow(std::max(0.f,x),1.f/2.2f)*255+.5f);}
            }else{memcpy(out,(uint8_t*)mapped+p*4,3);if(bgra)std::swap(out[0],out[2]);}
            out[3]=255;
        }
        char meta[512];snprintf(meta,sizeof meta,"driver=%s; format=%u; colorspace=%u; renderer=RDVK",gpu.caps.name,unsigned(format),unsigned(color_space));
        /* Fence and presentation completed; free GPU storage before JNI allocates its copy. */
        release();
        host->screenshot_pixels(id,pixels.data(),pixels.size(),w,h,4,meta);
    }
    void fail(){host->screenshot_pixels(id,nullptr,0,0,0,0,"capture failed");}
};
static std::mutex screenshot_prepare_mutex;
static std::shared_ptr<ScreenshotFrame> screenshot_prepared;
static std::vector<std::weak_ptr<ScreenshotFrame>> screenshot_recorded;
static std::atomic<bool> screenshot_preparing{false}, screenshot_prepared_ready{false};
static void screenshot_prepare(uint32_t id,SwapChainObject *s) {
    if(screenshot_preparing.exchange(true)){host->screenshot_pixels(id,nullptr,0,0,0,0,"capture busy");return;}
    auto capture=std::make_shared<ScreenshotFrame>();capture->id=id;capture->w=s->out_width;capture->h=s->out_height;
    capture->extent={s->image_width,s->image_height};
    capture->format=s->format;capture->transform=s->transform;capture->color_space=s->color_space;capture->generation=s->generation;
    try {std::thread([capture]{
        bool ok=false;try{ok=capture->create();}catch(...){}
        if(!ok || (host->screenshot_valid && !host->screenshot_valid(capture->id))){screenshot_preparing=false;capture->fail();return;}
        {std::lock_guard lock(screenshot_prepare_mutex);screenshot_prepared=capture;screenshot_prepared_ready=true;}
    }).detach();}catch(...){capture->fail();screenshot_preparing=false;}
}
static std::shared_ptr<ScreenshotFrame> screenshot_ready(SwapChainObject *s) {
    if(!screenshot_prepared_ready.exchange(false))return {};
    std::shared_ptr<ScreenshotFrame> capture;
    {std::lock_guard lock(screenshot_prepare_mutex);capture=std::move(screenshot_prepared);}
    screenshot_preparing=false;
    if(capture&&((host->screenshot_valid&&!host->screenshot_valid(capture->id))||capture->generation!=s->generation||capture->w!=s->out_width||capture->h!=s->out_height||capture->format!=s->format||capture->transform!=s->transform||capture->color_space!=s->color_space)){
        capture->fail();return {};
    }
    return capture;
}
static void screenshot_record(VkCommandBuffer cmd, std::shared_ptr<ScreenshotFrame> capture, VkImage output, bool draw) {
    capture->serial=gpu.serial();
    {std::lock_guard lock(screenshot_prepare_mutex);screenshot_recorded.erase(std::remove_if(screenshot_recorded.begin(),screenshot_recorded.end(),[](auto &w){return w.expired();}),screenshot_recorded.end());screenshot_recorded.push_back(capture);}
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    b.image=capture->image;b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    b.oldLayout=draw?VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;b.srcAccessMask=draw?VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT:VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
    vk.vkCmdPipelineBarrier(cmd,draw?VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT:VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
    b.image=output;b.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b.srcAccessMask=0;b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    vk.vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
    VkImageCopy copy{};copy.srcSubresource=copy.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.extent={capture->extent.width,capture->extent.height,1};
    vk.vkCmdCopyImage(cmd,capture->image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,output,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
    VkBufferImageCopy region{};region.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};region.imageExtent=copy.extent;
    vk.vkCmdCopyImageToBuffer(cmd,capture->image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,capture->buffer,1,&region);
    VkBufferMemoryBarrier ready{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};ready.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;ready.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    ready.srcQueueFamilyIndex=ready.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;ready.buffer=capture->buffer;ready.size=VK_WHOLE_SIZE;
    vk.vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,0,nullptr,1,&ready,0,nullptr);
    b.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;b.newLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=0;
    vk.vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,nullptr,0,nullptr,1,&b);
    gpu.defer([capture]{try{std::thread([capture]{try{capture->finish();}catch(...){capture->fail();}}).detach();}catch(...){capture->fail();}});
}
