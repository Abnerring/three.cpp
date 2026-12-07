// Device attachment storage. Source target/texture identities stay in the
// original WebGLRenderer/WebGLTextures; only native command handles reach here.
struct ManagedRenderbufferImage {
    Image image;
    VkFormat format=VK_FORMAT_UNDEFINED;
    VkImageAspectFlags aspect=VK_IMAGE_ASPECT_DEPTH_BIT;
    VkSampleCountFlagBits samples=VK_SAMPLE_COUNT_1_BIT;
    int glSamples=0;
    std::uint32_t width=0,height=0;
    bool initialized=false;
};
struct ManagedRenderbufferFormat {
    VkFormat format;
    VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageUsageFlags usage()const{
        if(aspect==VK_IMAGE_ASPECT_COLOR_BIT)
            return VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        return VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    }
};
static ManagedRenderbufferFormat managedRenderbufferFormat(std::uint32_t format){
    constexpr auto depth=VK_IMAGE_ASPECT_DEPTH_BIT;
    constexpr auto stencil=VK_IMAGE_ASPECT_STENCIL_BIT;
    switch(format){
    case 0x81a5:return {VK_FORMAT_D16_UNORM,depth};
    case 0x81a6:return {VK_FORMAT_X8_D24_UNORM_PACK32,depth};
    case 0x8cac:return {VK_FORMAT_D32_SFLOAT,depth};
    case 0x8d48:return {VK_FORMAT_S8_UINT,stencil};
    case 0x84f9:case 0x88f0:return {VK_FORMAT_D24_UNORM_S8_UINT,depth|stencil};
    case 0x8cad:return {VK_FORMAT_D32_SFLOAT_S8_UINT,depth|stencil};
    case 0x8d62:return {VK_FORMAT_R5G6B5_UNORM_PACK16};
    case 0x8056:return {VK_FORMAT_R4G4B4A4_UNORM_PACK16};
    case 0x8057:return {VK_FORMAT_R5G5B5A1_UNORM_PACK16};
    case 0x8059:return {VK_FORMAT_A2B10G10R10_UNORM_PACK32};
    case 0x8231:return {VK_FORMAT_R8_SINT};
    case 0x8232:return {VK_FORMAT_R8_UINT};
    case 0x8233:return {VK_FORMAT_R16_SINT};
    case 0x8234:return {VK_FORMAT_R16_UINT};
    case 0x8235:return {VK_FORMAT_R32_SINT};
    case 0x8236:return {VK_FORMAT_R32_UINT};
    case 0x8237:return {VK_FORMAT_R8G8_SINT};
    case 0x8238:return {VK_FORMAT_R8G8_UINT};
    case 0x8239:return {VK_FORMAT_R16G16_SINT};
    case 0x823a:return {VK_FORMAT_R16G16_UINT};
    case 0x823b:return {VK_FORMAT_R32G32_SINT};
    case 0x823c:return {VK_FORMAT_R32G32_UINT};
    case 0x8d8e:return {VK_FORMAT_R8G8B8A8_SINT};
    case 0x8d7c:return {VK_FORMAT_R8G8B8A8_UINT};
    case 0x8d88:return {VK_FORMAT_R16G16B16A16_SINT};
    case 0x8d76:return {VK_FORMAT_R16G16B16A16_UINT};
    case 0x8d82:return {VK_FORMAT_R32G32B32A32_SINT};
    case 0x8d70:return {VK_FORMAT_R32G32B32A32_UINT};
    case 0x906f:return {VK_FORMAT_A2B10G10R10_UINT_PACK32};
    default:return {managedTextureFormat(format).format};
    }
}
std::vector<int> managedRenderbufferSamples(std::uint32_t internalFormat)const{
    const auto format=managedRenderbufferFormat(internalFormat);
    VkImageFormatProperties properties{};
    if(api.vkGetPhysicalDeviceImageFormatProperties(physicalDevice,format.format,VK_IMAGE_TYPE_2D,
        VK_IMAGE_TILING_OPTIMAL,format.usage(),0,&properties)!=VK_SUCCESS)return {};
    std::vector<int> samples;
    for(int count=64;count>1;count/=2)
        if(properties.sampleCounts&std::uint32_t(count))samples.push_back(count);
    return samples;
}
struct ManagedRenderbufferStorage final:VulkanTextureCommands::RenderbufferStorage {
    std::weak_ptr<Lifecycle> lifecycle;
    std::shared_ptr<ManagedRenderbufferImage> image;
    explicit ManagedRenderbufferStorage(const std::shared_ptr<Lifecycle>& token):lifecycle(token){}
    Impl& owner()const{const auto token=lifecycle.lock();if(!token||!token->owner)throw JSTypeError("Native renderbuffer owner has been retired");return *token->owner;}
    void allocate(std::uint32_t internalFormat,int width,int height,int samples)override{
        allocateFormat(managedRenderbufferFormat(internalFormat), width, height, samples);
    }
    void allocateFormat(ManagedRenderbufferFormat format, int width, int height, int samples) {
        auto& r=owner();
        const auto sampleCount=std::uint32_t(std::max(1,samples));
        VkImageFormatProperties properties{};
        if(samples<0||(sampleCount&(sampleCount-1))||
            r.api.vkGetPhysicalDeviceImageFormatProperties(r.physicalDevice,format.format,VK_IMAGE_TYPE_2D,
            VK_IMAGE_TILING_OPTIMAL,format.usage(),0,&properties)!=VK_SUCCESS||
            std::uint32_t(width)>properties.maxExtent.width||std::uint32_t(height)>properties.maxExtent.height||
            !(properties.sampleCounts&sampleCount))
            throw std::invalid_argument("Vulkan device does not support the requested renderbuffer storage");
        if(r.recording)r.endFrame();
        auto replacement=std::shared_ptr<ManagedRenderbufferImage>(new ManagedRenderbufferImage{},[&r](auto* value){r.destroyImage(value->image);delete value;});
        replacement->format=format.format;replacement->aspect=format.aspect;
        replacement->width=std::uint32_t(width);replacement->height=std::uint32_t(height);
        replacement->samples=static_cast<VkSampleCountFlagBits>(sampleCount);replacement->glSamples=samples;
        if(width&&height)
            r.createImage(replacement->image,format.format,format.usage(),format.aspect,1,replacement->width,replacement->height,replacement->samples);
        image=std::move(replacement);
    }
};
struct ManagedFramebufferStorage final:VulkanTextureCommands::FramebufferStorage {
    struct Attachment {std::shared_ptr<ManagedTextureStorage> texture;std::shared_ptr<ManagedRenderbufferStorage> renderbuffer;std::uint32_t target=0;int level=0,layer=0;};
    std::weak_ptr<Lifecycle> lifecycle;
    std::map<std::uint32_t,Attachment> attachments;
    std::shared_ptr<GpuTarget> cached;
    std::vector<std::uint32_t> cachedOutputs;
    bool nodeRenderTarget = false;
    explicit ManagedFramebufferStorage(const std::shared_ptr<Lifecycle>& token):lifecycle(token){}
    Impl& owner()const{const auto token=lifecycle.lock();if(!token||!token->owner)throw JSTypeError("Native framebuffer owner has been retired");return *token->owner;}
    void resetTarget(){
        cached.reset();
        cachedOutputs.clear();
    }
    void texture(std::uint32_t attachment,const std::shared_ptr<VulkanTextureCommands::Storage>& value,std::uint32_t target,int level,int layer)override{
        Attachment next;next.target=target;next.level=level;next.layer=layer;
        if(value){next.texture=std::dynamic_pointer_cast<ManagedTextureStorage>(value);if(!next.texture)throw JSTypeError("Foreign Vulkan framebuffer texture");}
        for(const auto point:attachment==0x821a?std::vector<std::uint32_t>{0x8d00,0x8d20}:std::vector<std::uint32_t>{attachment})
            if(value)attachments[point]=next;else attachments.erase(point);
        resetTarget();
    }
    void renderbuffer(std::uint32_t attachment,const std::shared_ptr<VulkanTextureCommands::RenderbufferStorage>& value)override{
        Attachment next;if(value){next.renderbuffer=std::dynamic_pointer_cast<ManagedRenderbufferStorage>(value);if(!next.renderbuffer)throw JSTypeError("Foreign Vulkan framebuffer renderbuffer");}
        for(const auto point:attachment==0x821a?std::vector<std::uint32_t>{0x8d00,0x8d20}:std::vector<std::uint32_t>{attachment})
            if(value)attachments[point]=next;else attachments.erase(point);
        resetTarget();
    }
    const Attachment* color(std::uint32_t point=0x8ce0)const{
        const auto found=attachments.find(point);
        return found==attachments.end()?nullptr:&found->second;
    }
    const Attachment* depth()const{for(const auto point:{0x8d00u,0x821au})if(const auto found=attachments.find(point);found!=attachments.end())return &found->second;return nullptr;}
    const Attachment* stencil()const{
        const auto found=attachments.find(0x8d20);
        return found==attachments.end()?nullptr:&found->second;
    }
    std::uint32_t status(std::uint32_t)override{
        if(attachments.empty())return 0x8cd7;
        auto& renderer=owner();
        const auto mipExtent=[](std::uint32_t size,std::uint32_t level){return level<32?std::max(1u,size>>level):1u;};
        struct AttachedImage {const void* storage=nullptr;bool texture=false;std::uint32_t level=0,layer=0;};
        const auto sameImage=[](const AttachedImage& a,const AttachedImage& b){return a.storage==b.storage&&a.texture==b.texture&&a.level==b.level&&a.layer==b.layer;};
        AttachedImage depthImage,stencilImage;std::vector<AttachedImage> colorImages;
        std::uint32_t width=0,height=0;
        int samples=-1;
        for(const auto& [point,attachment]:attachments){
            AttachedImage image;std::uint32_t imageWidth=0,imageHeight=0;VkFormat format=VK_FORMAT_UNDEFINED;
            int imageSamples=0;
            if(attachment.texture){
                const auto& t=*attachment.texture;
                if(!t.resource||!t.resource->image.image||!t.config.width||!t.config.height||!t.shape.depth||attachment.level<0||std::uint32_t(attachment.level)>=t.config.levels)return 0x8cd6;
                const auto level=std::uint32_t(attachment.level);std::uint32_t definedLayer=0,layer=0;
                switch(t.shape.target){
                case 0x0de1:if(attachment.target!=0x0de1)return 0x8cd6;break;
                case 0x8513:
                    if(attachment.target<0x8515||attachment.target>0x851a)return 0x8cd6;
                    definedLayer=layer=attachment.target-0x8515;break;
                case 0x8c1a:
                    if(attachment.target!=0x8c1a||attachment.layer<0||std::uint32_t(attachment.layer)>=t.shape.layers())return 0x8cd6;
                    definedLayer=layer=std::uint32_t(attachment.layer);break;
                case 0x806f:
                    // A 3D mip is one defined volume; its selected z slice must
                    // fit that mip's depth, rather than the image's array layers.
                    if(attachment.target!=0x806f||attachment.layer<0||std::uint32_t(attachment.layer)>=mipExtent(t.shape.depth,level))return 0x8cd6;
                    layer=std::uint32_t(attachment.layer);break;
                default:return 0x8cd6;
                }
                if(!t.resource->xrImage&&!t.isDefined(definedLayer,level))return 0x8cd6;
                if(!t.immutable){
                    // ES 3.0.6 4.4.4.1: mutable non-base attachments require
                    // the complete mip chain, independently of MIN_FILTER.
                    const auto base=t.sampler.baseLevel;
                    if(base>=t.config.levels||t.sampler.maxLevel<base)return 0x8cd6;
                    auto size=std::max(mipExtent(t.config.width,base),mipExtent(t.config.height,base));
                    if(t.shape.target==0x806f)size=std::max(size,mipExtent(t.shape.depth,base));
                    auto last=base;while(size>1){size>>=1;++last;}last=std::min(last,t.sampler.maxLevel);
                    if(level<base||level>last)return 0x8cd6;
                    if(level!=base){
                        if(last>=t.config.levels||(t.shape.target==0x8513&&mipExtent(t.config.width,base)!=mipExtent(t.config.height,base)))return 0x8cd6;
                        for(std::uint32_t face=0;face<t.shape.layers();++face)for(auto mip=base;mip<=last;++mip)
                            if(!t.isDefined(face,mip))return 0x8cd6;
                    }
                }
                image={attachment.texture.get(),true,level,layer};format=t.config.format;
                imageWidth=mipExtent(t.config.width,level);imageHeight=mipExtent(t.config.height,level);
                if(t.resource->samples>VK_SAMPLE_COUNT_1_BIT)imageSamples=int(t.resource->samples);
            }else if(attachment.renderbuffer&&attachment.renderbuffer->image){
                const auto& r=*attachment.renderbuffer->image;if(!r.image.image||!r.width||!r.height)return 0x8cd6;
                image={attachment.renderbuffer.get(),false,0,0};format=r.format;imageWidth=r.width;imageHeight=r.height;
                imageSamples=r.glSamples;
            }else return 0x8cd6;
            const auto depthStencilAspect=depthStencilAspects(format);
            const auto aspect=depthStencilAspect?depthStencilAspect:format!=VK_FORMAT_UNDEFINED?VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT):0u;
            VkFormatFeatureFlags required=0;
            if(point>=0x8ce0&&point<0x8d00){
                if(!(aspect&VK_IMAGE_ASPECT_COLOR_BIT))return 0x8cd6;
                // These sized texture formats are not color-renderable in
                // WebGL 2, even when Vulkan can attach the corresponding image.
                if(format==VK_FORMAT_R8G8B8_SRGB||format==VK_FORMAT_R16G16B16_SFLOAT||format==VK_FORMAT_R32G32B32_SFLOAT)return 0x8cd6;
                // WebGL requires EXT_color_buffer_float. WebGPU render targets use the device's per-format capabilities.
                if(!nodeRenderTarget&&!renderer.managedFloatColorEnabled&&(format==VK_FORMAT_R16_SFLOAT||format==VK_FORMAT_R16G16_SFLOAT||format==VK_FORMAT_R16G16B16A16_SFLOAT||
                   format==VK_FORMAT_R32_SFLOAT||format==VK_FORMAT_R32G32_SFLOAT||format==VK_FORMAT_R32G32B32A32_SFLOAT||format==VK_FORMAT_B10G11R11_UFLOAT_PACK32))return 0x8cd6;
                required=VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
                for(const auto& other:colorImages)if(sameImage(other,image))return 0x8cdd;
                colorImages.push_back(image);
            }else{
                const auto requiredAspect=point==0x8d00?VK_IMAGE_ASPECT_DEPTH_BIT:point==0x8d20?VK_IMAGE_ASPECT_STENCIL_BIT:point==0x821a?VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT:0;
                if(!requiredAspect||(aspect&requiredAspect)!=requiredAspect)return 0x8cd6;
                required=VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
                if(point==0x8d00||point==0x821a)depthImage=image;
                if(point==0x8d20||point==0x821a)stencilImage=image;
            }
            VkFormatProperties properties{};renderer.api.vkGetPhysicalDeviceFormatProperties(renderer.physicalDevice,format,&properties);
            if(!(properties.optimalTilingFeatures&required))return 0x8cd6;
            // framebufferTextureLayer selects a two-dimensional image. The
            // containing 3D depth/array size is not an attachment dimension.
            if(width&&(width!=imageWidth||height!=imageHeight))return 0x8cd9;
            if(samples>=0&&samples!=imageSamples)return 0x8d56;
            width=imageWidth;height=imageHeight;
            samples=imageSamples;
        }
        if(depthImage.storage&&stencilImage.storage&&!sameImage(depthImage,stencilImage))return 0x8cdd;
        return 0x8cd5;
    }
    std::shared_ptr<GpuTarget> target(std::span<const std::uint32_t> outputs){
        auto& r=owner();
        if(status(0x8d40)!=0x8cd5)throw std::invalid_argument("Native Vulkan framebuffer is incomplete");

        const auto* depthAttachment=depth();
        const auto* stencilAttachment=stencil();
        // WebGL requires depth and stencil to refer to the same image when both are attached.
        const auto* d=depthAttachment?depthAttachment:stencilAttachment;
        const auto depthImage=d&&d->renderbuffer?d->renderbuffer->image:nullptr;
        const auto depthTexture=d&&d->texture?d->texture->resource:nullptr;
        const auto depthFormat=depthTexture?d->texture->config.format:depthImage?depthImage->format:VK_FORMAT_UNDEFINED;
        // The framebuffer dimensions and sample count come from the attached images,
        // including when all color outputs are NONE.
        const auto& first=attachments.begin()->second;
        const auto width=first.texture?std::max(1u,first.texture->config.width>>first.level):first.renderbuffer->image->width;
        const auto height=first.texture?std::max(1u,first.texture->config.height>>first.level):first.renderbuffer->image->height;
        const auto samples=first.texture?first.texture->resource->samples:first.renderbuffer->image->samples;
        const auto stillCurrent=[&]{
            if(!cached||!std::ranges::equal(cachedOutputs,outputs)||
               cached->width!=width||cached->height!=height||cached->samples!=samples||
               cached->managedDepthResource!=depthTexture||cached->managedDepthRenderbuffer!=depthImage)return false;
            for(std::size_t slot=0;slot<outputs.size();++slot){
                const auto* c=outputs[slot]?color(outputs[slot]):nullptr;
                if(c&&(cached->managedColors[slot].texture!=(c->texture?c->texture->resource:nullptr)||
                       cached->managedColors[slot].renderbuffer!=(c->renderbuffer?c->renderbuffer->image:nullptr)))return false;
            }
            return true;
        };
        if(stillCurrent())return cached;

        const auto layer=[](const Attachment& a){
            if(a.texture->shape.target==0x8513)return a.target-0x8515;
            if(a.texture->shape.target==0x8c1a||a.texture->shape.target==0x806f)return std::uint32_t(a.layer);
            return 0u;
        };
        const auto createView=[&](VkImage image,VkFormat format,VkImageAspectFlags aspect,
                                  std::uint32_t mip,std::uint32_t slice,VkImageView& view){
            VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            info.image=image;info.viewType=VK_IMAGE_VIEW_TYPE_2D;info.format=format;
            info.subresourceRange={aspect,mip,1,slice,1};
            check(r.api.vkCreateImageView(r.device,&info,nullptr,&view),"vkCreateImageView(native framebuffer attachment)");
        };
        auto result=std::shared_ptr<GpuTarget>(new GpuTarget{},[&r](auto* value){
            if(value->framebuffer)r.api.vkDestroyFramebuffer(r.device,value->framebuffer,nullptr);
            for(const auto& color:value->managedColors)
                if(color.texture&&color.view)r.api.vkDestroyImageView(r.device,color.view,nullptr);
            if(value->managedDepthView)r.api.vkDestroyImageView(r.device,value->managedDepthView,nullptr);
            delete value;
        });
        result->managedAttachment=true;
        result->colorFormat=VK_FORMAT_UNDEFINED;
        result->width=width;
        result->height=height;
        result->samples=samples;

        result->managedColors.resize(outputs.size());
        std::vector<VkFormat> formats(outputs.size(),VK_FORMAT_UNDEFINED);
        std::vector<VkImageView> views;
        for(std::size_t slot=0;slot<outputs.size();++slot){
            const auto* c=outputs[slot]?color(outputs[slot]):nullptr;
            if(!c)continue;
            auto& native=result->managedColors[slot];
            if(c->texture){
                native.texture=c->texture->resource;
                native.image=native.texture->image.image;
                native.format=c->texture->config.format;
                native.mip=std::uint32_t(c->level);
                native.layer=layer(*c);
                native.volume=c->texture->shape.target==0x806f;
                createView(native.image,native.format,VK_IMAGE_ASPECT_COLOR_BIT,native.mip,native.layer,native.view);
            }else{
                native.renderbuffer=c->renderbuffer->image;
                native.image=native.renderbuffer->image.image;
                native.format=native.renderbuffer->format;
                native.view=native.renderbuffer->image.view;
            }
            formats[slot]=native.format;
            views.push_back(native.view);
        }

        // The typed Vulkan compatibility entry point reads attachment zero.
        if(!result->managedColors.empty()){
            const auto& firstColor=result->managedColors.front();
            result->colorFormat=firstColor.format;
            if(firstColor.texture){
                result->color=firstColor.texture->image;
                if (!firstColor.texture->xrImage)
                    result->pixels.resize(std::size_t(result->width)*result->height*colorPixelBytes(result->colorFormat));
            }else if(firstColor.renderbuffer){
                result->color=firstColor.renderbuffer->image;
            }
        }

        result->managedDepthFormat=depthFormat;
        result->managedDepthAspects=depthStencilAspects(depthFormat);
        if(depthAttachment)result->managedDepthAttachments|=VK_IMAGE_ASPECT_DEPTH_BIT;
        if(stencilAttachment)result->managedDepthAttachments|=VK_IMAGE_ASPECT_STENCIL_BIT;
        if(depthTexture){
            if(d->texture->shape.target==0x806f)throw std::logic_error("Native 3D texture framebuffer slices are not implemented");
            result->managedDepthTexture=true;
            result->managedDepthResource=depthTexture;
            result->depth=depthTexture->image;
            result->managedDepthMip=std::uint32_t(d->level);
            result->managedDepthLayer=layer(*d);
            createView(result->depth.image,depthFormat,result->managedDepthAspects,
                       result->managedDepthMip,result->managedDepthLayer,result->managedDepthView);
            views.push_back(result->managedDepthView);
        }else if(depthImage){
            result->managedDepthRenderbuffer=depthImage;
            result->depth=depthImage->image;
            views.push_back(depthImage->image.view);
        }

        result->nativeRenderPass=r.renderPassFor(formats,depthFormat,result->samples);
        VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        info.renderPass=result->nativeRenderPass;
        info.attachmentCount=std::uint32_t(views.size());
        info.pAttachments=views.data();
        info.width=result->width;info.height=result->height;info.layers=1;
        check(r.api.vkCreateFramebuffer(r.device,&info,nullptr,&result->framebuffer),"vkCreateFramebuffer(native framebuffer)");
        cachedOutputs.assign(outputs.begin(),outputs.end());
        cached=std::move(result);
        return cached;
    }
};
bool managedFramebufferColorOutput=true;
void requireTypedFramebuffer(){
    if(managedTextureCommands&&!managedTextureCommands->boundFramebuffer(0x8ca9).isNull())
        throw std::logic_error("Bind the default framebuffer before using a typed framebuffer operation");
    if(!active||!active->managedAttachment)return;
    if(!rendering){selectManagedFramebuffer();return;}
    throw std::logic_error("A typed framebuffer operation cannot interrupt an active managed render");
}
unsigned managedFramebufferDepthBits(){
    const auto handle=managedTextureCommands->boundFramebuffer(0x8ca9);
    if(handle.isNull()){
        switch(screenDepthFormat){case VK_FORMAT_D16_UNORM:case VK_FORMAT_D16_UNORM_S8_UINT:return 16;case VK_FORMAT_X8_D24_UNORM_PACK32:case VK_FORMAT_D24_UNORM_S8_UINT:return 24;case VK_FORMAT_UNDEFINED:case VK_FORMAT_S8_UINT:return 0;default:return 32;}
    }
    const auto fb=std::dynamic_pointer_cast<ManagedFramebufferStorage>(managedTextureCommands->framebufferStorage(handle));
    if(!fb)return 0;const auto depth=fb->depth();if(!depth)return 0;
    const auto format=depth->texture?depth->texture->config.format:depth->renderbuffer&&depth->renderbuffer->image?depth->renderbuffer->image->format:VK_FORMAT_UNDEFINED;
    if(format==VK_FORMAT_UNDEFINED)return 0;
    switch(format){case VK_FORMAT_D16_UNORM:case VK_FORMAT_D16_UNORM_S8_UINT:return 16;case VK_FORMAT_X8_D24_UNORM_PACK32:case VK_FORMAT_D24_UNORM_S8_UINT:return 24;case VK_FORMAT_S8_UINT:return 0;default:return 32;}
}
unsigned managedFramebufferStencilBits(){
    const auto handle=managedTextureCommands->boundFramebuffer(0x8ca9);
    if(handle.isNull())return depthStencilAspects(screenDepthFormat)&VK_IMAGE_ASPECT_STENCIL_BIT?8:0;
    const auto fb=std::dynamic_pointer_cast<ManagedFramebufferStorage>(managedTextureCommands->framebufferStorage(handle));
    const auto stencil=fb?fb->stencil():nullptr;
    if(!stencil)return 0;
    const auto format=stencil->texture?stencil->texture->config.format:
        stencil->renderbuffer&&stencil->renderbuffer->image?stencil->renderbuffer->image->format:VK_FORMAT_UNDEFINED;
    return depthStencilAspects(format)&VK_IMAGE_ASPECT_STENCIL_BIT?8:0;
}
bool selectManagedFramebuffer(){
    const auto handle=managedTextureCommands->boundFramebuffer(0x8ca9);
    std::shared_ptr<GpuTarget> next;
    if(!handle.isNull()){
        const auto fb=std::dynamic_pointer_cast<ManagedFramebufferStorage>(managedTextureCommands->framebufferStorage(handle));
        if(!fb)throw JSTypeError("Native draw framebuffer is unavailable");
        if(fb->status(0x8d40)!=0x8cd5){managedNativeError(0x0506);return false;}
        auto outputs=managedTextureCommands->framebufferDrawBuffers(handle);
        for(auto& output:outputs)if(output&&!fb->color(output))output=0;
        next=fb->target(outputs);
        managedFramebufferColorOutput=std::ranges::any_of(outputs,[](auto output){return output!=0;});
    }else{
        const auto outputs=managedTextureCommands->framebufferDrawBuffers(handle);
        managedFramebufferColorOutput=!outputs.empty()&&outputs[0]!=0;
    }
    if((next&&next==active)||(!next&&!active->managedAttachment))return true;
    if(recording)endFrame();
    if(next){if(!active->managedAttachment)managedScreenTarget=active;active=std::move(next);}
    else {if(!managedScreenTarget)throw std::logic_error("Native default framebuffer is unavailable");active=std::move(managedScreenTarget);}
    width=active->width;height=active->height;activeCubeFace=0;
    const auto size=active->pixels.size();
    if(size&&readback.size!=size){auto replacement=createBuffer(size,VK_BUFFER_USAGE_TRANSFER_DST_BIT);destroyBuffer(readback);readback=replacement;}
    return true;
}
static std::shared_ptr<ManagedRenderbufferImage> managedDepthRenderbuffer(const GpuTarget& target){
    return target.managedDepthRenderbuffer;
}
enum class ManagedColorType { NonInteger, Signed, Unsigned };
static ManagedColorType managedColorType(VkFormat format){
    switch(format){
    case VK_FORMAT_R8_SINT:case VK_FORMAT_R16_SINT:case VK_FORMAT_R32_SINT:
    case VK_FORMAT_R8G8_SINT:case VK_FORMAT_R16G16_SINT:case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R8G8B8A8_SINT:case VK_FORMAT_R16G16B16A16_SINT:case VK_FORMAT_R32G32B32A32_SINT:
        return ManagedColorType::Signed;
    case VK_FORMAT_R8_UINT:case VK_FORMAT_R16_UINT:case VK_FORMAT_R32_UINT:
    case VK_FORMAT_R8G8_UINT:case VK_FORMAT_R16G16_UINT:case VK_FORMAT_R32G32_UINT:
    case VK_FORMAT_R8G8B8A8_UINT:case VK_FORMAT_R16G16B16A16_UINT:case VK_FORMAT_R32G32B32A32_UINT:
    case VK_FORMAT_A2B10G10R10_UINT_PACK32:
        return ManagedColorType::Unsigned;
    default:return ManagedColorType::NonInteger;
    }
}
void managedFramebufferBarrier(VkImage image,VkImageAspectFlags aspect,VkImageLayout before,VkImageLayout after,VkAccessFlags source,VkAccessFlags destination,VkPipelineStageFlags sourceStage,VkPipelineStageFlags destinationStage,std::uint32_t mip=0,std::uint32_t layer=0,VkCommandBuffer commands=VK_NULL_HANDLE,std::uint32_t layerCount=1){
    // A depth texture can be read by compute between framebuffer draws, copies and resolves.
    if (aspect & VK_IMAGE_ASPECT_DEPTH_BIT) {
        if (before == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
            sourceStage |= nodeTextureShaderStages();
        if (after == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
            destinationStage |= nodeTextureShaderStages();
    }
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};barrier.srcAccessMask=source;barrier.dstAccessMask=destination;
    barrier.oldLayout=before;barrier.newLayout=after;barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    barrier.image=image;barrier.subresourceRange={aspect,mip,1,layer,layerCount};
    api.vkCmdPipelineBarrier(commands?commands:commandBuffer,sourceStage,destinationStage,0,0,nullptr,0,nullptr,1,&barrier);
}
static bool previousVolumeAttachmentSharesMip(std::span<const ManagedColorAttachment> colors, std::size_t slot) {
    const auto& current = colors[slot];
    return current.volume && std::ranges::any_of(colors.first(slot), [&](const auto& previous) {
        return previous.image == current.image && previous.mip == current.mip;
    });
}

void beginManagedFramebufferFrame(bool clearColor,bool clearDepth,const Color& color,HIGH_PRECISION alpha,bool srgb,
                                  bool storageAccess=false,VkRenderPass renderPass=VK_NULL_HANDLE,
                                  DepthInitialization depthInitialization=DepthInitialization::Legacy){
    activeDescriptorPool=0;
    for(auto pool:descriptorPools)check(api.vkResetDescriptorPool(device,pool,0),"vkResetDescriptorPool");
    check(api.vkResetCommandBuffer(commandBuffer,0),"vkResetCommandBuffer(native framebuffer)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commandBuffer,&begin),"vkBeginCommandBuffer(native framebuffer)");
    if(storageAccess)beginGraphicsStorageAccess();
    std::vector<VkClearAttachment> initialColors;
    for(std::uint32_t slot=0;slot<active->managedColors.size();++slot){
        const auto& attachment=active->managedColors[slot];
        if(attachment.renderbuffer&&!attachment.renderbuffer->initialized){
            managedFramebufferBarrier(attachment.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                0,VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
            VkClearAttachment clear{};
            clear.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
            clear.colorAttachment=slot;
            initialColors.push_back(clear);
        }else if(attachment.texture&&!attachment.texture->xrImage&&!previousVolumeAttachmentSharesMip(active->managedColors,slot)){
            managedFramebufferBarrier(attachment.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                attachment.mip,attachment.layoutLayer(),VK_NULL_HANDLE,attachment.volume?VK_REMAINING_ARRAY_LAYERS:1);
        }
    }
    bool initializeDepth=false;
    if(active->depth.image&&active->managedDepthTexture){
        managedFramebufferBarrier(active->depth.image,active->managedDepthAspects,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
            active->managedDepthMip,active->managedDepthLayer);
    }else if(const auto depth=managedDepthRenderbuffer(*active)){
        initializeDepth=!depth->initialized;
        if(initializeDepth)managedFramebufferBarrier(depth->image.image,depth->aspect,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,0,
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT);
    }
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};pass.renderPass=renderPass?renderPass:activeRenderPass();pass.framebuffer=active->framebuffer;pass.renderArea.extent={width,height};
    api.vkCmdBeginRenderPass(commandBuffer,&pass,VK_SUBPASS_CONTENTS_INLINE);recording=true;++recordingEpoch;
    if(!initialColors.empty()){
        const VkClearRect rectangle{pass.renderArea,0,1};
        api.vkCmdClearAttachments(commandBuffer,std::uint32_t(initialColors.size()),initialColors.data(),1,&rectangle);
    }
    if(initializeDepth){
        // Initialize both physical aspects of a packed renderbuffer. Later GL
        // clears and depth/stencil tests only use the attached aspects.
        VkClearAttachment clear{};
        clear.aspectMask=active->managedDepthAspects;
        clear.clearValue.depthStencil={depthInitialization==DepthInitialization::Zero||reversedDepth?0.f:1.f,0};
        VkClearRect rectangle{};
        rectangle.rect=pass.renderArea;
        rectangle.layerCount=1;
        api.vkCmdClearAttachments(commandBuffer,1,&clear,1,&rectangle);
    }
    clearAttachments(clearColor&&managedFramebufferColorOutput,clearDepth,color,alpha,srgb);applyViewportAndScissor();
}
void endManagedFramebufferFrame(){
    api.vkCmdEndRenderPass(commandBuffer);
    restoreSampledRenderTargets();
    if(active->depth.image&&active->managedDepthTexture)
        managedFramebufferBarrier(active->depth.image,active->managedDepthAspects,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            active->managedDepthMip,active->managedDepthLayer);
    const bool copyToHost=!active->pixels.empty();
    for(std::uint32_t slot=0;slot<active->managedColors.size();++slot){
        const auto& attachment=active->managedColors[slot];
        if(!attachment.texture||attachment.texture->xrImage||previousVolumeAttachmentSharesMip(active->managedColors,slot))continue;
        auto layout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkAccessFlags access=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        VkPipelineStageFlags stage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        const auto layerCount=attachment.volume?VK_REMAINING_ARRAY_LAYERS:1;
        if(slot==0&&copyToHost){
            managedFramebufferBarrier(attachment.image,VK_IMAGE_ASPECT_COLOR_BIT,layout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                access,VK_ACCESS_TRANSFER_READ_BIT,stage,VK_PIPELINE_STAGE_TRANSFER_BIT,
                attachment.mip,attachment.layoutLayer(),VK_NULL_HANDLE,layerCount);
            VkBufferImageCopy copy{};
            copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,attachment.mip,attachment.layoutLayer(),1};
            copy.imageOffset.z=attachment.volume?std::int32_t(attachment.layer):0;
            copy.imageExtent={width,height,1};
            api.vkCmdCopyImageToBuffer(commandBuffer,attachment.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback.buffer,1,&copy);
            layout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            access=VK_ACCESS_TRANSFER_READ_BIT;
            stage=VK_PIPELINE_STAGE_TRANSFER_BIT;
        }
        managedFramebufferBarrier(attachment.image,VK_IMAGE_ASPECT_COLOR_BIT,layout,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            access,VK_ACCESS_SHADER_READ_BIT,stage,VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            attachment.mip,attachment.layoutLayer(),VK_NULL_HANDLE,layerCount);
    }
    if(copyToHost){
        VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        api.vkCmdPipelineBarrier(commandBuffer,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
    }
    check(api.vkEndCommandBuffer(commandBuffer),"vkEndCommandBuffer(native framebuffer)");recording=false;
    check(api.vkResetFences(device,1,&fence),"vkResetFences(native framebuffer)");VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&commandBuffer;
    check(api.vkQueueSubmit(queue,1,&submit,fence),"vkQueueSubmit(native framebuffer)");targetSubmissionPending=true;
    check(api.vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX),"vkWaitForFences(native framebuffer)");targetSubmissionPending=false;
    for(const auto& attachment:active->managedColors)
        if(attachment.renderbuffer)attachment.renderbuffer->initialized=true;
    if(copyToHost){
        void* mapped=nullptr;check(api.vkMapMemory(device,readback.memory,0,readback.size,0,&mapped),"vkMapMemory(native framebuffer)");
        std::memcpy(active->pixels.data(),mapped,active->pixels.size());api.vkUnmapMemory(device,readback.memory);
    }
    active->initialized=true;
    if(const auto depth=managedDepthRenderbuffer(*active))depth->initialized=true;
    collectRetiredTargets();
}
#include "renderers/vulkan/VulkanManagedDepthResolve.inc"

struct ManagedTransferColor {
    VkImage image = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    std::uint32_t width = 0, height = 0, mip = 0, layer = 0;
    int z = 0;
    bool screen = false;
    bool volume = false;
    TextureRef texture;
    std::shared_ptr<ManagedRenderbufferImage> renderbuffer;

    VkImageSubresourceLayers subresource() const {
        return {VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1};
    }
    bool sharesSubresource(const ManagedTransferColor& other) const {
        return image == other.image && mip == other.mip && layer == other.layer;
    }
    bool shaderReadableAtRest() const {
        return texture && !texture->xrImage;
    }
    bool allowsTransfer(VkImageUsageFlags usage) const {
        return !texture || !texture->xrImage || (texture->xrImage->usage & usage) == usage;
    }
    VkImageLayout idleLayout() const {
        return shaderReadableAtRest() ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
};

static ManagedTransferColor managedTransferTextureColor(const ManagedTextureStorage& storage,
                                                       std::uint32_t mip, std::uint32_t layer) {
    ManagedTransferColor color;
    if (!storage.resource) return color;
    color.volume = storage.shape.target == 0x806f;
    if (color.volume) color.z = int(layer);
    else if (storage.shape.target == 0x8513 || storage.shape.target == 0x8c1a) color.layer = layer;
    color.texture = storage.resource;
    color.image = color.texture->image.image;
    color.format = storage.config.format;
    color.mip = mip;
    color.width = std::max(1u, storage.config.width >> mip);
    color.height = std::max(1u, storage.config.height >> mip);
    return color;
}

static ManagedTransferColor managedTransferColor(const ManagedFramebufferStorage::Attachment& attachment) {
    if (const auto& storage = attachment.texture) {
        const auto layer = storage->shape.target == 0x8513 ? attachment.target - 0x8515 : std::uint32_t(attachment.layer);
        return managedTransferTextureColor(*storage, std::uint32_t(attachment.level), layer);
    }
    ManagedTransferColor color;
    if (attachment.renderbuffer && attachment.renderbuffer->image) {
        color.renderbuffer = attachment.renderbuffer->image;
        color.image = color.renderbuffer->image.image;
        color.format = color.renderbuffer->format;
        color.samples = color.renderbuffer->samples;
        color.width = color.renderbuffer->width;
        color.height = color.renderbuffer->height;
    }
    return color;
}

static ManagedTransferColor managedScreenColor(const GpuTarget& surface) {
    ManagedTransferColor color;
    color.image = surface.color.image;
    color.format = surface.colorFormat;
    color.width = surface.width;
    color.height = surface.height;
    color.screen = true;
    return color;
}

std::shared_ptr<GpuTarget> managedTransferScreen() {
    if (!active) ensureBoundTarget();
    return active->managedAttachment ? managedScreenTarget : active;
}

static constexpr auto managedTransferShaderStage = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
static constexpr auto managedTransferAttachmentStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
static constexpr auto managedTransferAttachmentAccess = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
static constexpr auto managedTransferStage = VK_PIPELINE_STAGE_TRANSFER_BIT;

void managedTransferColorBarrier(VkCommandBuffer commands, const ManagedTransferColor& image,
    VkImageLayout from, VkImageLayout to, VkAccessFlags fromAccess, VkAccessFlags toAccess,
    VkPipelineStageFlags fromStage, VkPipelineStageFlags toStage) {
    managedFramebufferBarrier(image.image, VK_IMAGE_ASPECT_COLOR_BIT, from, to, fromAccess, toAccess,
        fromStage, toStage, image.mip, image.layer, commands, image.volume ? VK_REMAINING_ARRAY_LAYERS : 1);
}

void prepareManagedTransferColor(VkCommandBuffer commands, const ManagedTransferColor& color,
    VkImageLayout layout, VkAccessFlags access) {
    if (color.renderbuffer && !color.renderbuffer->initialized) {
        constexpr auto clearLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        managedTransferColorBarrier(commands, color, VK_IMAGE_LAYOUT_UNDEFINED, clearLayout,
            0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, managedTransferStage);
        const VkClearColorValue zero{};
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        api.vkCmdClearColorImage(commands, color.image, clearLayout, &zero, 1, &range);
        managedTransferColorBarrier(commands, color, clearLayout, layout, VK_ACCESS_TRANSFER_WRITE_BIT,
            access, managedTransferStage, managedTransferStage);
    } else {
        managedTransferColorBarrier(commands, color, color.idleLayout(), layout,
            color.shaderReadableAtRest() ? VK_ACCESS_SHADER_READ_BIT : managedTransferAttachmentAccess, access,
            color.shaderReadableAtRest() ? managedTransferShaderStage : managedTransferAttachmentStage, managedTransferStage);
    }
}

void restoreManagedTransferColor(VkCommandBuffer commands, const ManagedTransferColor& color,
    VkImageLayout layout, VkAccessFlags access) {
    managedTransferColorBarrier(commands, color, layout, color.idleLayout(), access,
        color.shaderReadableAtRest() ? VK_ACCESS_SHADER_READ_BIT : managedTransferAttachmentAccess, managedTransferStage,
        color.shaderReadableAtRest() ? managedTransferShaderStage : managedTransferAttachmentStage);
}

std::shared_ptr<Image> createManagedBlitIntermediate(const ManagedTransferColor& source,
    const ManagedTransferColor& destination) {
    // Without maintenance8 a blit involving a 3D image must use layer zero
    // on both sides. Route nonzero array layers through a single-layer image.
    if (!(source.volume || destination.volume) || !(source.layer || destination.layer)) return {};
    const auto& array = source.volume ? destination : source;
    auto image = std::shared_ptr<Image>(new Image{}, [this](Image* value) {
        destroyImage(*value);
        delete value;
    });
    createImage(*image, array.format, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        VK_IMAGE_ASPECT_COLOR_BIT, 1, array.width, array.height, VK_SAMPLE_COUNT_1_BIT, false);
    return image;
}

void recordManagedColorBlit(VkCommandBuffer commands, const ManagedTransferColor& source,
    VkImageLayout sourceLayout, const ManagedTransferColor& destination, VkImageLayout destinationLayout,
    VkImageBlit region, VkFilter filter, const Image* intermediate) {
    if (!intermediate) {
        api.vkCmdBlitImage(commands, source.image, sourceLayout, destination.image, destinationLayout, 1, &region, filter);
        return;
    }

    const auto image = intermediate->image;
    constexpr VkImageSubresourceLayers subresource{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    constexpr auto readLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    constexpr auto writeLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    managedFramebufferBarrier(image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, writeLayout,
        0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, managedTransferStage, 0, 0, commands);
    const auto prepareRead = [&] {
        managedFramebufferBarrier(image, VK_IMAGE_ASPECT_COLOR_BIT, writeLayout, readLayout,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, managedTransferStage, managedTransferStage,
            0, 0, commands);
    };

    if (!source.volume) {
        // Preserve the full source mip so linear filtering sees the same edge texels.
        const VkImageCopy copy{region.srcSubresource, {}, subresource, {}, {source.width, source.height, 1}};
        api.vkCmdCopyImage(commands, source.image, sourceLayout, image, writeLayout, 1, &copy);
        prepareRead();
        region.srcSubresource = subresource;
        api.vkCmdBlitImage(commands, image, readLayout, destination.image, destinationLayout, 1, &region, filter);
    } else {
        const auto targetSubresource = region.dstSubresource;
        region.dstSubresource = subresource;
        api.vkCmdBlitImage(commands, source.image, sourceLayout, image, writeLayout, 1, &region, filter);
        prepareRead();
        // Copy only the blitted rectangle. The endpoints may be reversed on either axis.
        const auto& a = region.dstOffsets[0];
        const auto& b = region.dstOffsets[1];
        const VkOffset3D offset{std::min(a.x, b.x), std::min(a.y, b.y), 0};
        const VkExtent3D extent{std::uint32_t(std::abs(a.x - b.x)), std::uint32_t(std::abs(a.y - b.y)), 1};
        const VkImageCopy copy{subresource, offset, targetSubresource, offset, extent};
        api.vkCmdCopyImage(commands, image, readLayout, destination.image, destinationLayout, 1, &copy);
    }
}

std::uint32_t blitManagedFramebuffer(const VulkanTextureCommands::Blit& blit){
    constexpr std::uint32_t invalidOperation=0x0502,colorBit=0x4000,depthBit=0x0100,stencilBit=0x0400;
    if(blit.mask&~(colorBit|depthBit|stencilBit))return invalidOperation;
    const auto readFramebuffer=std::dynamic_pointer_cast<ManagedFramebufferStorage>(blit.read);
    const auto drawFramebuffer=std::dynamic_pointer_cast<ManagedFramebufferStorage>(blit.draw);
    if((blit.read&&!readFramebuffer)||(blit.draw&&!drawFramebuffer))return invalidOperation;
    const auto screen=(!blit.read||!blit.draw)?managedTransferScreen():nullptr;
    std::vector<ManagedTransferColor> destinations;
    if(blit.mask&colorBit){
        for(const auto point:blit.drawBuffers){
            if(!point)continue;
            if(drawFramebuffer){
                // The source MRT resolve temporarily moves one pair to attachment
                // zero while draw-buffer state still lists every original slot.
                const auto attachment=drawFramebuffer->color(point);
                if(!attachment)continue;
                destinations.push_back(managedTransferColor(*attachment));
            }else if(point==0x0405u&&screen){
                destinations.push_back(managedScreenColor(*screen));
            }
        }
    }
    const bool copyColor=!destinations.empty();
    ManagedTransferColor source;
    if(copyColor){
        if(readFramebuffer){
            const auto attachment=readFramebuffer->color(blit.readBuffer);
            if(attachment)source=managedTransferColor(*attachment);
        }else if(blit.readBuffer==0x0405u&&screen){
            source=managedScreenColor(*screen);
        }
        if(!source.image || !source.allowsTransfer(VK_IMAGE_USAGE_TRANSFER_SRC_BIT))return invalidOperation;
    }
    VkImageAspectFlags resolveAspects=0;
    if(blit.mask&depthBit)resolveAspects|=VK_IMAGE_ASPECT_DEPTH_BIT;
    if(blit.mask&stencilBit)resolveAspects|=VK_IMAGE_ASPECT_STENCIL_BIT;
    if(!copyColor&&!resolveAspects)return 0;
    const bool linear=blit.filter==0x2601;
    const bool resolve=copyColor&&source.samples!=VK_SAMPLE_COUNT_1_BIT;
    const auto colorType=managedColorType(source.format);
    for(const auto& destination:destinations){
        if(!destination.image||!destination.allowsTransfer(VK_IMAGE_USAGE_TRANSFER_DST_BIT)||destination.samples!=VK_SAMPLE_COUNT_1_BIT||
            (source.sharesSubresource(destination)&&source.z==destination.z))
            return invalidOperation;
        if(colorType!=managedColorType(destination.format)||(linear&&colorType!=ManagedColorType::NonInteger))
            return invalidOperation;
        if(resolve&&(linear||!blit.read||!blit.draw||destination.volume||source.format!=destination.format||blit.source!=blit.destination))
            return invalidOperation;
    }
    std::shared_ptr<GpuTarget> sourceDepth,destinationDepth;
    bool resolveDepth=false;
    if(resolveAspects){
        if(linear||!readFramebuffer||!drawFramebuffer)return invalidOperation;
        const auto supportedDepth=[](const ManagedFramebufferStorage& framebuffer){
            const auto* attachment=framebuffer.depth();
            if(!attachment)attachment=framebuffer.stencil();
            return attachment&&(!attachment->texture||attachment->texture->shape.target!=0x806f);
        };
        if(!supportedDepth(*readFramebuffer)||!supportedDepth(*drawFramebuffer))return invalidOperation;
        sourceDepth=readFramebuffer->target({});
        destinationDepth=drawFramebuffer->target({});
        resolveDepth=sourceDepth->samples!=VK_SAMPLE_COUNT_1_BIT;
        const bool sameSubresource=sourceDepth->depth.image==destinationDepth->depth.image&&
            sourceDepth->managedDepthMip==destinationDepth->managedDepthMip&&
            sourceDepth->managedDepthLayer==destinationDepth->managedDepthLayer;
        if(destinationDepth->samples!=VK_SAMPLE_COUNT_1_BIT||sameSubresource||
            sourceDepth->managedDepthFormat!=destinationDepth->managedDepthFormat||
            (resolveDepth&&blit.source!=blit.destination)||
            (resolveAspects&sourceDepth->managedDepthAttachments)!=resolveAspects||
            (resolveAspects&destinationDepth->managedDepthAttachments)!=resolveAspects)return invalidOperation;
    }
    const auto coordinates=[](const std::array<int,4>& rect,const ManagedTransferColor& target){
        if(!target.screen)return rect;
        return std::array<int,4>{rect[0],int(target.height)-rect[1],rect[2],int(target.height)-rect[3]};
    };
    auto src=blit.source,dst=blit.destination;
    // Clip the mapped source and destination together. A fractional edge in
    // a scaled copy needs sampling in a draw pass rather than integral VkImageBlit offsets.
    for(int axis=0;axis<2;++axis){
        const double s=src[axis],d=dst[axis],ds=double(src[axis+2])-s,dd=double(dst[axis+2])-d;
        if(ds==0||dd==0)return 0;
        const double sourceSize=copyColor?(axis?source.height:source.width):(axis?sourceDepth->height:sourceDepth->width);
        const double destinationSize=copyColor?(axis?destinations.front().height:destinations.front().width):
            (axis?destinationDepth->height:destinationDepth->width);
        double low=0,high=destinationSize;
        if(currentScissorTest){
            const double offset=axis?gpuScissor.y:gpuScissor.x, extent=axis?gpuScissor.w:gpuScissor.z;
            low=std::max(low,std::trunc(offset));
            high=std::min(high,std::trunc(offset)+std::trunc(extent));
        }
        if(low>=high)return 0;
        const double sa=-s/ds,sb=(sourceSize-s)/ds,da=(low-d)/dd,db=(high-d)/dd;
        const double first=std::max({0.0,std::min(sa,sb),std::min(da,db)});
        const double last=std::min({1.0,std::max(sa,sb),std::max(da,db)});
        if(first>=last)return 0;
        const double edges[]={s+ds*first,s+ds*last,d+dd*first,d+dd*last};
        if(std::any_of(std::begin(edges),std::end(edges),[](double edge){return std::abs(std::round(edge)-edge)>1.e-6;}))
            return invalidOperation;
        src[axis]=int(std::round(edges[0]));src[axis+2]=int(std::round(edges[1]));
        dst[axis]=int(std::round(edges[2]));dst[axis+2]=int(std::round(edges[3]));
    }
    const auto depthSourceRect=src;
    const auto depthDestinationRect=dst;
    if(copyColor){
        src=coordinates(src,source);
        dst=coordinates(dst,destinations.front());
    }
    const auto delta=[](const auto& rectangle,int axis){return rectangle[axis+2]-rectangle[axis];};
    const bool directDepthCopy=delta(depthSourceRect,0)==delta(depthDestinationRect,0)&&
        delta(depthSourceRect,1)==delta(depthDestinationRect,1);
    if(resolveAspects&&!resolveDepth&&!directDepthCopy){
        VkFormatProperties features{};
        api.vkGetPhysicalDeviceFormatProperties(physicalDevice,sourceDepth->managedDepthFormat,&features);
        constexpr auto required=VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_BLIT_DST_BIT;
        if((features.optimalTilingFeatures&required)!=required)return invalidOperation;
    }
    const auto directCopy=[&](const ManagedTransferColor& destination){
        return source.format==destination.format&&delta(src,0)==delta(dst,0)&&delta(src,1)==delta(dst,1);
    };
    for(const auto& destination:destinations){
        if(resolve||directCopy(destination))continue;
        VkFormatProperties sourceFeatures{},destinationFeatures{};
        api.vkGetPhysicalDeviceFormatProperties(physicalDevice,source.format,&sourceFeatures);
        api.vkGetPhysicalDeviceFormatProperties(physicalDevice,destination.format,&destinationFeatures);
        VkFormatFeatureFlags required=VK_FORMAT_FEATURE_BLIT_SRC_BIT;
        if(linear)required|=VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if((sourceFeatures.optimalTilingFeatures&required)!=required||
            !(destinationFeatures.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT))return invalidOperation;
    }

    std::shared_ptr<ManagedDepthResolvePass> depthResolve;
    if(resolveDepth){
        const auto attachment=[](const GpuTarget& target){
            return ManagedDepthResolveAttachment{target.managedDepthTexture?target.managedDepthView:target.depth.view,
                target.managedDepthFormat,target.samples,target.managedDepthAspects,{target.width,target.height}};
        };
        depthResolve=createManagedDepthResolve(attachment(*sourceDepth),attachment(*destinationDepth),resolveAspects);
        if(!depthResolve)return invalidOperation;
    }
    if(recording)endFrame();
    std::vector<std::shared_ptr<Image>> intermediates;
    intermediates.reserve(destinations.size());
    for (const auto& destination : destinations) {
        intermediates.push_back(resolve || directCopy(destination) ? nullptr :
            createManagedBlitIntermediate(source, destination));
    }
    Buffer screenReadback{};
    const auto releaseReadback=[this](Buffer* buffer){destroyBuffer(*buffer);};
    std::unique_ptr<Buffer,decltype(releaseReadback)> readbackGuard(&screenReadback,releaseReadback);
    if(copyColor&&!blit.draw)screenReadback=createBuffer(screen->pixels.size(),VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    const auto commandBufferForBlit=textureCommandBuffer;
    check(api.vkResetCommandBuffer(commandBufferForBlit,0),"vkResetCommandBuffer(framebuffer blit)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commandBufferForBlit,&begin),"vkBeginCommandBuffer(framebuffer blit)");
    const auto commandScreenColor = screen ? managedScreenColor(*screen) : ManagedTransferColor{};
    const bool initializeScreen=copyColor&&screen&&!(screen->initializedLayers&1u);
    if(initializeScreen){
        std::array<VkClearAttachment, 2> clears{};
        std::uint32_t clearCount = 0;
        if (!screen->screenColorInitialized) {
            managedTransferColorBarrier(commandBufferForBlit, commandScreenColor,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0,
                managedTransferAttachmentAccess, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, managedTransferAttachmentStage);
            clears[clearCount++].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        }
        const auto aspects = depthStencilAspects(screen->depthAttachmentFormat);
        if (aspects && !screen->screenDepthInitialized) {
            managedFramebufferBarrier(screen->depth.image, aspects, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 0,
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                0, 0, commandBufferForBlit);
            auto& clear = clears[clearCount++];
            clear.aspectMask = aspects;
            clear.clearValue.depthStencil = {reversedDepth ? 0.f : 1.f, 0};
        }
        if (clearCount) {
            VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            pass.renderPass = renderPassFor(screen->colorFormat, screen->depthAttachmentFormat);
            pass.framebuffer = screen->framebuffer;
            pass.renderArea.extent = {screen->width, screen->height};
            api.vkCmdBeginRenderPass(commandBufferForBlit, &pass, VK_SUBPASS_CONTENTS_INLINE);
            const VkClearRect rectangle{pass.renderArea, 0, 1};
            api.vkCmdClearAttachments(commandBufferForBlit, clearCount, clears.data(), 1, &rectangle);
            api.vkCmdEndRenderPass(commandBufferForBlit);
        }
    }
    constexpr auto shaderStage=managedTransferShaderStage;
    constexpr auto transferStage=managedTransferStage;
    constexpr auto readLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,writeLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    if(copyColor){
        // Layout transitions cover the entire volume mip, even when only one slice is copied.
        const bool sharesSourceMip = std::any_of(destinations.begin(), destinations.end(),
            [&](const ManagedTransferColor& target) { return source.sharesSubresource(target); });
        const auto sourceLayout = sharesSourceMip ? VK_IMAGE_LAYOUT_GENERAL : readLayout;
        const VkAccessFlags sourceAccess = sharesSourceMip
            ? VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_TRANSFER_READ_BIT;
        prepareManagedTransferColor(commandBufferForBlit,source,sourceLayout,sourceAccess);
        const VkOffset3D srcOffset{std::min(src[0],src[2]),std::min(src[1],src[3]),source.z};
        const VkExtent3D extent{std::uint32_t(std::abs(delta(src,0))),std::uint32_t(std::abs(delta(src,1))),1};
        for(std::size_t index = 0; index < destinations.size(); ++index){
            const auto& destination = destinations[index];
            const bool sharedMip = source.sharesSubresource(destination);
            const auto destinationLayout = sharedMip ? VK_IMAGE_LAYOUT_GENERAL : writeLayout;
            const VkOffset3D dstOffset{std::min(dst[0],dst[2]),std::min(dst[1],dst[3]),destination.z};
            if(!sharedMip)
                prepareManagedTransferColor(commandBufferForBlit,destination,destinationLayout,VK_ACCESS_TRANSFER_WRITE_BIT);
            if(resolve){
                const VkImageResolve region{source.subresource(),srcOffset,destination.subresource(),dstOffset,extent};
                api.vkCmdResolveImage(commandBufferForBlit,source.image,sourceLayout,destination.image,destinationLayout,1,&region);
            }else if(directCopy(destination)){
                const VkImageCopy region{source.subresource(),srcOffset,destination.subresource(),dstOffset,extent};
                api.vkCmdCopyImage(commandBufferForBlit,source.image,sourceLayout,destination.image,destinationLayout,1,&region);
            }else{
                VkImageBlit region{};
                region.srcSubresource=source.subresource();
                region.dstSubresource=destination.subresource();
                region.srcOffsets[0]={src[0],src[1],source.z};
                region.srcOffsets[1]={src[2],src[3],source.z+1};
                region.dstOffsets[0]={dst[0],dst[1],destination.z};
                region.dstOffsets[1]={dst[2],dst[3],destination.z+1};
                recordManagedColorBlit(commandBufferForBlit, source, sourceLayout, destination, destinationLayout,
                    region, linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST, intermediates[index].get());
            }
            if(destination.screen){
                managedTransferColorBarrier(commandBufferForBlit,destination,writeLayout,readLayout,
                    VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,transferStage,transferStage);
                VkBufferImageCopy copyToHost{};
                copyToHost.imageSubresource=destination.subresource();
                copyToHost.imageExtent={destination.width,destination.height,1};
                api.vkCmdCopyImageToBuffer(commandBufferForBlit,destination.image,readLayout,screenReadback.buffer,1,&copyToHost);
                VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
                api.vkCmdPipelineBarrier(commandBufferForBlit,transferStage,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
                restoreManagedTransferColor(commandBufferForBlit,destination,readLayout,VK_ACCESS_TRANSFER_READ_BIT);
            }else if(!sharedMip){
                restoreManagedTransferColor(commandBufferForBlit,destination,destinationLayout,VK_ACCESS_TRANSFER_WRITE_BIT);
            }
        }
        restoreManagedTransferColor(commandBufferForBlit,source,sourceLayout,sourceAccess);
    }
    std::shared_ptr<ManagedRenderbufferImage> sourceDepthBuffer,destinationDepthBuffer;
    if(resolveAspects&&!resolveDepth){
        sourceDepthBuffer=managedDepthRenderbuffer(*sourceDepth);
        destinationDepthBuffer=managedDepthRenderbuffer(*destinationDepth);
        recordManagedDepthCopy(commandBufferForBlit,*sourceDepth,*destinationDepth,resolveAspects,
            depthSourceRect,depthDestinationRect,directDepthCopy);
    }else if(depthResolve){
        sourceDepthBuffer=managedDepthRenderbuffer(*sourceDepth);
        destinationDepthBuffer=managedDepthRenderbuffer(*destinationDepth);
        constexpr auto depthLayout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        constexpr auto shaderLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        const auto depthBarrier=[&](const GpuTarget& target,VkImageLayout from,VkImageLayout to,
            VkAccessFlags readAccess,VkAccessFlags writeAccess,VkPipelineStageFlags fromStage,VkPipelineStageFlags toStage){
            managedFramebufferBarrier(target.depth.image,target.managedDepthAspects,from,to,readAccess,writeAccess,
                fromStage,toStage,target.managedDepthMip,target.managedDepthLayer,commandBufferForBlit);
        };
        const auto prepareDepth=[&](const GpuTarget& target,const std::shared_ptr<ManagedRenderbufferImage>& renderbuffer){
            if(!renderbuffer){
                depthBarrier(target,shaderLayout,depthLayout,VK_ACCESS_SHADER_READ_BIT,
                    managedDepthResolveReadAccess|managedDepthResolveWriteAccess,shaderStage,managedDepthResolveStages);
            }else if(!renderbuffer->initialized){
                constexpr auto transferLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                depthBarrier(target,VK_IMAGE_LAYOUT_UNDEFINED,transferLayout,0,VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,transferStage);
                const VkClearDepthStencilValue clear{reversedDepth?0.f:1.f,0};
                const VkImageSubresourceRange range{target.managedDepthAspects,0,1,0,1};
                api.vkCmdClearDepthStencilImage(commandBufferForBlit,target.depth.image,transferLayout,&clear,1,&range);
                depthBarrier(target,transferLayout,depthLayout,VK_ACCESS_TRANSFER_WRITE_BIT,
                    managedDepthResolveReadAccess|managedDepthResolveWriteAccess,transferStage,managedDepthResolveStages);
            }
        };
        prepareDepth(*sourceDepth,sourceDepthBuffer);
        prepareDepth(*destinationDepth,destinationDepthBuffer);
        const VkRect2D area{{std::min(dst[0],dst[2]),std::min(dst[1],dst[3])},
            {std::uint32_t(std::abs(delta(dst,0))),std::uint32_t(std::abs(delta(dst,1)))}};
        recordManagedDepthResolve(commandBufferForBlit,*depthResolve,area);
        const auto restoreDepth=[&](const GpuTarget& target){
            if(target.managedDepthTexture)
                depthBarrier(target,depthLayout,shaderLayout,managedDepthResolveWriteAccess,
                    VK_ACCESS_SHADER_READ_BIT,managedDepthResolveStages,shaderStage);
        };
        restoreDepth(*sourceDepth);
        restoreDepth(*destinationDepth);
    }
    check(api.vkEndCommandBuffer(commandBufferForBlit),"vkEndCommandBuffer(framebuffer blit)");
    check(api.vkResetFences(device,1,&textureFence),"vkResetFences(framebuffer blit)");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&commandBufferForBlit;
    check(api.vkQueueSubmit(queue,1,&submit,textureFence),"vkQueueSubmit(framebuffer blit)");
    check(api.vkWaitForFences(device,1,&textureFence,VK_TRUE,UINT64_MAX),"vkWaitForFences(framebuffer blit)");
    if(source.renderbuffer)source.renderbuffer->initialized=true;
    for(const auto& destination:destinations)
        if(destination.renderbuffer)destination.renderbuffer->initialized=true;
    if(sourceDepthBuffer)sourceDepthBuffer->initialized=true;
    if(destinationDepthBuffer)destinationDepthBuffer->initialized=true;
    if(initializeScreen){screen->initializedLayers|=1u;screen->initialized=true;}
    if(copyColor&&!blit.draw){
        void* mapped=nullptr;
        check(api.vkMapMemory(device,screenReadback.memory,0,screenReadback.size,0,&mapped),"vkMapMemory(framebuffer blit)");
        std::memcpy(screen->pixels.data(),mapped,screen->pixels.size());
        api.vkUnmapMemory(device,screenReadback.memory);
        // A blit can be the first command writing to the default draw
        // framebuffer after rendering offscreen. Publish its pixels immediately.
        selectManagedFramebuffer();
    }
    return 0;
}
struct ManagedReadFormat {
    std::uint32_t format=0,type=0,components=0,componentBytes=0;
    bool packed=false;
};

static ManagedReadFormat managedReadFormat(VkFormat format) {
    switch(format){
    case VK_FORMAT_R8_UNORM:return {0x1903,0x1401,1,1};
    case VK_FORMAT_R8G8_UNORM:return {0x8227,0x1401,2,1};
    case VK_FORMAT_R8G8B8_UNORM:case VK_FORMAT_R8G8B8_SRGB:return {0x1907,0x1401,3,1};
    case VK_FORMAT_R8G8B8A8_UNORM:case VK_FORMAT_R8G8B8A8_SRGB:return {0x1908,0x1401,4,1};
    case VK_FORMAT_B8G8R8A8_UNORM:case VK_FORMAT_B8G8R8A8_SRGB:return {0x80e1,0x1401,4,1};
    case VK_FORMAT_R16_SFLOAT:return {0x1903,0x140b,1,2};
    case VK_FORMAT_R16G16_SFLOAT:return {0x8227,0x140b,2,2};
    case VK_FORMAT_R16G16B16A16_SFLOAT:return {0x1908,0x140b,4,2};
    case VK_FORMAT_R32_SFLOAT:return {0x1903,0x1406,1,4};
    case VK_FORMAT_R32G32_SFLOAT:return {0x8227,0x1406,2,4};
    case VK_FORMAT_R32G32B32A32_SFLOAT:return {0x1908,0x1406,4,4};
    case VK_FORMAT_R8_SINT:return {0x8d94,0x1400,1,1};
    case VK_FORMAT_R8_UINT:return {0x8d94,0x1401,1,1};
    case VK_FORMAT_R16_SINT:return {0x8d94,0x1402,1,2};
    case VK_FORMAT_R16_UINT:return {0x8d94,0x1403,1,2};
    case VK_FORMAT_R32_SINT:return {0x8d94,0x1404,1,4};
    case VK_FORMAT_R32_UINT:return {0x8d94,0x1405,1,4};
    case VK_FORMAT_R8G8_SINT:return {0x8228,0x1400,2,1};
    case VK_FORMAT_R8G8_UINT:return {0x8228,0x1401,2,1};
    case VK_FORMAT_R16G16_SINT:return {0x8228,0x1402,2,2};
    case VK_FORMAT_R16G16_UINT:return {0x8228,0x1403,2,2};
    case VK_FORMAT_R32G32_SINT:return {0x8228,0x1404,2,4};
    case VK_FORMAT_R32G32_UINT:return {0x8228,0x1405,2,4};
    case VK_FORMAT_R8G8B8A8_SINT:return {0x8d99,0x1400,4,1};
    case VK_FORMAT_R8G8B8A8_UINT:return {0x8d99,0x1401,4,1};
    case VK_FORMAT_R16G16B16A16_SINT:return {0x8d99,0x1402,4,2};
    case VK_FORMAT_R16G16B16A16_UINT:return {0x8d99,0x1403,4,2};
    case VK_FORMAT_R32G32B32A32_SINT:return {0x8d99,0x1404,4,4};
    case VK_FORMAT_R32G32B32A32_UINT:return {0x8d99,0x1405,4,4};
    case VK_FORMAT_A2B10G10R10_UINT_PACK32:return {0x8d99,0x8368,4,0,true};
    default:return {};
    }
}

template <class Destination, class Source>
static void unpackManagedIntegerRead(const std::byte* source, std::byte* destination,
    std::uint32_t components) {
    std::array<Destination,4> color{0,0,0,1};
    for(std::uint32_t channel=0;channel<components;++channel){
        Source value;
        std::memcpy(&value,source+channel*sizeof(Source),sizeof(Source));
        color[channel]=value;
    }
    std::memcpy(destination,color.data(),sizeof(color));
}

static void convertManagedIntegerRead(const ManagedReadFormat& native,
    const std::byte* source,std::byte* destination) {
    switch(native.type){
    case 0x1400:unpackManagedIntegerRead<std::int32_t,std::int8_t>(source,destination,native.components);break;
    case 0x1401:unpackManagedIntegerRead<std::uint32_t,std::uint8_t>(source,destination,native.components);break;
    case 0x1402:unpackManagedIntegerRead<std::int32_t,std::int16_t>(source,destination,native.components);break;
    case 0x1403:unpackManagedIntegerRead<std::uint32_t,std::uint16_t>(source,destination,native.components);break;
    case 0x1404:unpackManagedIntegerRead<std::int32_t,std::int32_t>(source,destination,native.components);break;
    case 0x1405:unpackManagedIntegerRead<std::uint32_t,std::uint32_t>(source,destination,native.components);break;
    case 0x8368:{
        std::uint32_t packed;
        std::memcpy(&packed,source,sizeof(packed));
        const std::array<std::uint32_t,4> color{
            packed&0x3ffu,(packed>>10)&0x3ffu,(packed>>20)&0x3ffu,packed>>30
        };
        std::memcpy(destination,color.data(),sizeof(color));
        break;
    }
    }
}

ManagedTransferColor managedReadColor(const std::shared_ptr<VulkanTextureCommands::FramebufferStorage>& storage,
    std::uint32_t point) {
    if(!storage){
        if(point==0x0405u)
            if(const auto screen=managedTransferScreen())return managedScreenColor(*screen);
    }else if(const auto framebuffer=std::dynamic_pointer_cast<ManagedFramebufferStorage>(storage)){
        if(const auto attachment=framebuffer->color(point))return managedTransferColor(*attachment);
    }
    return {};
}

JSValue managedImplementationColorRead(std::uint32_t name) {
    const auto handle=managedTextureCommands->boundFramebuffer(0x8ca8);
    const auto buffer=managedTextureCommands->framebufferReadBuffer(handle);
    auto storage=handle.isNull()?nullptr:managedTextureCommands->framebufferStorage(handle);
    if(!storage||storage->status(0x8ca8)==0x8cd5){
        const auto format=managedReadFormat(managedReadColor(storage,buffer).format);
        if(format.format)return name==0x8b9b?format.format:format.type;
    }
    managedNativeError(0x0502);
    return 0;
}

struct ManagedReadSubmission final : VulkanTextureCommands::Sync {
    explicit ManagedReadSubmission(Impl& renderer) : owner(&renderer) {}
    ~ManagedReadSubmission() override { release(); }

    Impl* owner;
    const void* user = nullptr;
    Buffer staging;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    ManagedTransferColor source;
    std::shared_ptr<GpuTarget> screen;

    void release() noexcept {
        if (!owner) return;
        if (commands) owner->api.vkFreeCommandBuffers(owner->device, owner->commandPool, 1, &commands);
        if (fence) owner->api.vkDestroyFence(owner->device, fence, nullptr);
        owner->destroyBuffer(staging);
        source = {};
        screen.reset();
        owner = nullptr;
    }

    std::uint32_t clientWait(std::uint64_t timeout) override {
        if (!owner) return 0x911d; // WAIT_FAILED
        const auto status = owner->api.vkGetFenceStatus(owner->device, fence);
        if (status == VK_SUCCESS) return 0x911a; // ALREADY_SIGNALED
        if (status != VK_NOT_READY) return 0x911d;
        if (!timeout) return 0x911b; // TIMEOUT_EXPIRED
        const auto waited = owner->api.vkWaitForFences(owner->device, 1, &fence, VK_TRUE, timeout);
        if (waited == VK_SUCCESS) return 0x911c; // CONDITION_SATISFIED
        return waited == VK_TIMEOUT ? 0x911b : 0x911d;
    }
};

void collectManagedReadSubmissions() {
    std::erase_if(pendingManagedReads, [](const auto& submission) {
        return !submission->owner ||
            (submission.use_count() == 1 && submission->clientWait(0) == 0x911a);
    });
}

void releaseManagedReadSubmissions() {
    for (const auto& submission : pendingManagedReads) submission->release();
    pendingManagedReads.clear();
}

void submitManagedRead(const std::shared_ptr<ManagedReadSubmission>& submission) {
    VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    check(api.vkCreateFence(device, &fenceInfo, nullptr, &submission->fence), "vkCreateFence(framebuffer read)");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = submission->commands ? 1u : 0u;
    submit.pCommandBuffers = submission->commands ? &submission->commands : nullptr;
    // Track the submission even if JavaScript-visible handles are deleted before GPU completion.
    pendingManagedReads.push_back(submission);
    const auto status = api.vkQueueSubmit(queue, 1, &submit, submission->fence);
    if (status != VK_SUCCESS) pendingManagedReads.pop_back();
    check(status, "vkQueueSubmit(framebuffer read)");
}

std::shared_ptr<VulkanTextureCommands::Sync> submitManagedReadFence() {
    if (recording) endFrame();
    collectManagedReadSubmissions();
    auto submission = std::make_shared<ManagedReadSubmission>(*this);
    submitManagedRead(submission);
    return submission;
}

struct ManagedFramebufferReadback final : VulkanTextureCommands::Readback {
    std::shared_ptr<ManagedReadSubmission> submission;
    ManagedReadFormat native;
    std::size_t width = 0, height = 0;
    std::size_t sourcePixelBytes = 0, destPixelBytes = 0;
    bool direct = false, integerRGBA = false, halfToFloat = false, flipY = false;

    std::vector<std::byte> takePixels() override {
        const auto completion = submission->clientWait(UINT64_MAX);
        if (completion != 0x911a && completion != 0x911c)
            throw std::runtime_error("Vulkan framebuffer readback fence wait failed");
        const auto sourceStride = width * sourcePixelBytes;
        const auto destStride = width * destPixelBytes;
        std::vector<std::byte> pixels(destStride * height);
        auto& renderer = *submission->owner;
        const auto& staging = submission->staging;
        void* mapped = nullptr;
        check(renderer.api.vkMapMemory(renderer.device, staging.memory, 0, staging.size, 0, &mapped),
            "vkMapMemory(framebuffer readback)");
        const auto* data = static_cast<const std::byte*>(mapped);
        for (std::size_t row = 0; row < height; ++row) {
            const auto* src = data + (flipY ? height - row - 1 : row) * sourceStride;
            auto* dst = pixels.data() + row * destStride;
            if (direct) {
                std::memcpy(dst, src, sourceStride);
                continue;
            }
            for (std::size_t col = 0; col < width; ++col) {
                if (integerRGBA) {
                    convertManagedIntegerRead(native, src, dst);
                } else if (halfToFloat) {
                    float components[]{0.f, 0.f, 0.f, 1.f};
                    for (std::uint32_t i = 0; i < native.components; ++i) {
                        std::uint16_t bits;
                        std::memcpy(&bits, src + sizeof(bits) * i, sizeof(bits));
                        components[i] = float(fromHalfFloat(bits));
                    }
                    std::memcpy(dst, components, sizeof(components));
                } else {
                    std::memcpy(dst, src, sourcePixelBytes);
                    if (native.format == 0x80e1) std::swap(dst[0], dst[2]); // BGRA8 requested as RGBA8
                    if (native.components < 4) {
                        auto* alpha = dst + 3 * native.componentBytes;
                        if (native.type == 0x1401) *alpha = std::byte{255};
                        else if (native.type == 0x140b) {
                            constexpr std::uint16_t one = 0x3c00;
                            std::memcpy(alpha, &one, sizeof(one));
                        } else {
                            constexpr float one = 1.f;
                            std::memcpy(alpha, &one, sizeof(one));
                        }
                    }
                }
                src += sourcePixelBytes;
                dst += destPixelBytes;
            }
        }
        renderer.api.vkUnmapMemory(renderer.device, staging.memory);
        submission->release();
        return pixels;
    }
};

std::uint32_t readManagedColorPixels(VulkanTextureCommands::ReadPixels& read, const ManagedTransferColor& color) {
    constexpr std::uint32_t invalidOperation = 0x0502;
    if (!color.image || !color.allowsTransfer(VK_IMAGE_USAGE_TRANSFER_SRC_BIT) || color.samples != VK_SAMPLE_COUNT_1_BIT) return invalidOperation;
    const auto native = managedReadFormat(color.format);
    if (!native.format) return invalidOperation;
    const bool direct = read.format == native.format && read.type == native.type;
    const auto colorType = managedColorType(color.format);
    const bool integer = colorType != ManagedColorType::NonInteger;
    const bool integerRGBA = integer && read.format == 0x8d99 &&
        read.type == (colorType == ManagedColorType::Signed ? 0x1404u : 0x1405u);
    const bool expand = !integer && read.format == 0x1908 &&
        (read.type == native.type || (read.type == 0x1406 && native.type == 0x140b));
    if (!direct && !integerRGBA && !expand) return invalidOperation;
    if (!read.width || !read.height) return 0;
    const auto left = std::clamp<std::int64_t>(read.x, 0, color.width);
    const auto bottom = std::clamp<std::int64_t>(read.y, 0, color.height);
    const auto right = std::clamp<std::int64_t>(std::int64_t(read.x) + read.width, 0, color.width);
    const auto top = std::clamp<std::int64_t>(std::int64_t(read.y) + read.height, 0, color.height);
    if (left >= right || bottom >= top) return 0;
    read.region = {int(left - read.x), int(bottom - read.y), int(right - left), int(top - bottom)};

    if (recording) endFrame();
    collectManagedReadSubmissions();
    auto transfer = std::make_shared<ManagedReadSubmission>(*this);
    transfer->source = color;
    if (color.screen) transfer->screen = managedTransferScreen();

    auto readback = std::make_shared<ManagedFramebufferReadback>();
    readback->submission = transfer;
    readback->native = native;
    readback->width = std::size_t(read.region.width);
    readback->height = std::size_t(read.region.height);
    readback->direct = direct;
    readback->integerRGBA = integerRGBA;
    readback->halfToFloat = native.type == 0x140b && read.type == 0x1406;
    readback->flipY = color.screen;
    readback->sourcePixelBytes = native.packed ? sizeof(std::uint32_t) : native.components * native.componentBytes;
    readback->destPixelBytes = direct ? readback->sourcePixelBytes :
        (integerRGBA || readback->halfToFloat) ? 16 : 4 * native.componentBytes;
    transfer->staging = createBuffer(readback->width * readback->height * readback->sourcePixelBytes,
        VK_BUFFER_USAGE_TRANSFER_DST_BIT);

    // Every in-flight read has its own command buffer, fence and host-visible storage.
    VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocate.commandPool = commandPool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    check(api.vkAllocateCommandBuffers(device, &allocate, &transfer->commands),
        "vkAllocateCommandBuffers(framebuffer readback)");
    const auto commands = transfer->commands;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer(framebuffer readback)");
    constexpr auto layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    const bool initializeColor = transfer->screen && !(transfer->screen->initializedLayers & 1u) &&
        !transfer->screen->screenColorInitialized;
    if (initializeColor) {
        constexpr auto clearLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        managedTransferColorBarrier(commands, color, VK_IMAGE_LAYOUT_UNDEFINED, clearLayout, 0,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, managedTransferStage);
        VkClearColorValue zero{};
        zero.float32[3] = managedContextAlpha ? 0.f : 1.f;
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        api.vkCmdClearColorImage(commands, color.image, clearLayout, &zero, 1, &range);
        managedTransferColorBarrier(commands, color, clearLayout, layout, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_ACCESS_TRANSFER_READ_BIT, managedTransferStage, managedTransferStage);
    } else {
        prepareManagedTransferColor(commands, color, layout, VK_ACCESS_TRANSFER_READ_BIT);
    }
    VkBufferImageCopy copy{};
    copy.imageSubresource = color.subresource();
    copy.imageOffset = {int(left), color.screen ? int(color.height - top) : int(bottom), color.z};
    copy.imageExtent = {std::uint32_t(read.region.width), std::uint32_t(read.region.height), 1};
    api.vkCmdCopyImageToBuffer(commands, color.image, layout, transfer->staging.buffer, 1, &copy);
    restoreManagedTransferColor(commands, color, layout, VK_ACCESS_TRANSFER_READ_BIT);
    VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    api.vkCmdPipelineBarrier(commands, managedTransferStage, VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
        &host, 0, nullptr, 0, nullptr);
    check(api.vkEndCommandBuffer(commands), "vkEndCommandBuffer(framebuffer readback)");
    submitManagedRead(transfer);
    if (initializeColor) transfer->screen->screenColorInitialized = true;
    if (color.renderbuffer) color.renderbuffer->initialized = true;
    if (read.asynchronous) read.pending = std::move(readback);
    else read.pixels = readback->takePixels();
    return 0;
}

std::uint32_t readManagedFramebuffer(VulkanTextureCommands::ReadPixels& read) {
    return readManagedColorPixels(read, managedReadColor(read.read, read.readBuffer));
}

bool managedFeedbackLoop(std::uint32_t unit,std::uint32_t target)const{
    const auto framebuffer=managedTextureCommands->boundFramebuffer(0x8ca9);if(framebuffer.isNull())return false;
    const auto fb=std::dynamic_pointer_cast<ManagedFramebufferStorage>(managedTextureCommands->framebufferStorage(framebuffer));
    const auto handle=managedTextureCommands->boundTexture(unit,target);if(!fb||handle.isNull())return false;
    const auto storage=std::dynamic_pointer_cast<ManagedTextureStorage>(managedTextureCommands->storage(handle));if(!storage||!storage->resource)return false;
    const auto [base,last]=storage->samplingRange();
    for(const auto& [point,attachment]:fb->attachments)
        if(attachment.texture==storage&&attachment.level>=0&&std::uint32_t(attachment.level)>=base&&std::uint32_t(attachment.level)<=last)return true;
    return false;
}
