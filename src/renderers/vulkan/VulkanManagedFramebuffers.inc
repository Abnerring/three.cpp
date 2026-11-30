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
        return VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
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
        auto& r=owner();
        const auto format=managedRenderbufferFormat(internalFormat);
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
    TextureRef cachedColor,cachedDepthTexture;
    std::shared_ptr<ManagedRenderbufferImage> cachedColorRenderbuffer,cachedDepth;
    explicit ManagedFramebufferStorage(const std::shared_ptr<Lifecycle>& token):lifecycle(token){}
    Impl& owner()const{const auto token=lifecycle.lock();if(!token||!token->owner)throw JSTypeError("Native framebuffer owner has been retired");return *token->owner;}
    void resetTarget(){
        cached.reset();cachedColor.reset();cachedColorRenderbuffer.reset();cachedDepth.reset();cachedDepthTexture.reset();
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
    const Attachment* color()const{const auto found=attachments.find(0x8ce0);return found==attachments.end()?nullptr:&found->second;}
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
                if(!t.isDefined(definedLayer,level))return 0x8cd6;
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
                // Sampling alone does not enable floating color attachments.
                if(!renderer.managedFloatColorEnabled&&(format==VK_FORMAT_R16_SFLOAT||format==VK_FORMAT_R16G16_SFLOAT||format==VK_FORMAT_R16G16B16A16_SFLOAT||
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
    std::shared_ptr<GpuTarget> target(){
        auto& r=owner();if(status(0x8d40)!=0x8cd5)throw std::invalid_argument("Native Vulkan framebuffer is incomplete");
        if(!color())throw std::logic_error("Native framebuffer rendering requires COLOR_ATTACHMENT0");
        const auto& c=*color();const auto storage=c.texture;
        const auto depthAttachment=depth();
        const auto stencilAttachment=stencil();
        // WebGL completeness requires both attachment points to select the same
        // image when depth and stencil are used together. Vulkan binds it once.
        const auto d=depthAttachment?depthAttachment:stencilAttachment;
        const auto colorTexture=storage?storage->resource:TextureRef{};
        const auto colorRenderbuffer=c.renderbuffer?c.renderbuffer->image:std::shared_ptr<ManagedRenderbufferImage>{};
        const auto depthImage=d&&d->renderbuffer?d->renderbuffer->image:std::shared_ptr<ManagedRenderbufferImage>{};
        const auto depthTexture=d&&d->texture?d->texture->resource:TextureRef{};
        const auto depthFormat=depthTexture?d->texture->config.format:depthImage?depthImage->format:VK_FORMAT_UNDEFINED;
        if(attachments.size()>1u+unsigned(bool(depthAttachment))+unsigned(bool(stencilAttachment)))
            throw std::logic_error("Native multiple framebuffer color attachments are not implemented");
        if(cached&&cachedColor==colorTexture&&cachedColorRenderbuffer==colorRenderbuffer&&cachedDepth==depthImage&&cachedDepthTexture==depthTexture)return cached;
        if((storage&&storage->shape.target==0x806f)||(depthTexture&&d->texture->shape.target==0x806f))throw std::logic_error("Native 3D texture framebuffer slices are not implemented");
        auto result=std::shared_ptr<GpuTarget>(new GpuTarget{},[&r](auto* value){
            if(value->framebuffer)r.api.vkDestroyFramebuffer(r.device,value->framebuffer,nullptr);
            if(value->faceView)r.api.vkDestroyImageView(r.device,value->faceView,nullptr);
            if(value->managedDepthView)r.api.vkDestroyImageView(r.device,value->managedDepthView,nullptr);
            delete value;
        });
        result->managedAttachment=true;
        result->managedDepthFormat=depthFormat;
        result->managedDepthAspects=depthStencilAspects(depthFormat);
        if(depthAttachment)result->managedDepthAttachments|=VK_IMAGE_ASPECT_DEPTH_BIT;
        if(stencilAttachment)result->managedDepthAttachments|=VK_IMAGE_ASPECT_STENCIL_BIT;
        if(colorRenderbuffer){
            result->color=colorRenderbuffer->image;result->colorFormat=colorRenderbuffer->format;
            result->width=colorRenderbuffer->width;result->height=colorRenderbuffer->height;
            result->samples=colorRenderbuffer->samples;
            result->attachmentOwners.push_back(colorRenderbuffer);
        }else{
            result->color=colorTexture->image;result->colorFormat=storage->config.format;
            result->imageMip=std::uint32_t(c.level);
            result->imageLayer=storage->shape.target==0x8513?c.target-0x8515:storage->shape.target==0x8c1a?std::uint32_t(c.layer):0u;
            result->width=std::max(1u,storage->config.width>>c.level);result->height=std::max(1u,storage->config.height>>c.level);
            result->attachmentOwners.push_back(colorTexture);
            VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};view.image=result->color.image;view.viewType=VK_IMAGE_VIEW_TYPE_2D;view.format=result->colorFormat;
            view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,result->imageMip,1,result->imageLayer,1};
            check(r.api.vkCreateImageView(r.device,&view,nullptr,&result->faceView),"vkCreateImageView(native framebuffer)");
        }
        if(depthTexture){
            result->managedDepthTexture=true;result->depth=depthTexture->image;result->attachmentOwners.push_back(depthTexture);
            result->managedDepthMip=std::uint32_t(d->level);
            result->managedDepthLayer=d->texture->shape.target==0x8513?d->target-0x8515:d->texture->shape.target==0x8c1a?std::uint32_t(d->layer):0u;
            VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};view.image=result->depth.image;view.viewType=VK_IMAGE_VIEW_TYPE_2D;view.format=depthFormat;
            view.subresourceRange={result->managedDepthAspects,result->managedDepthMip,1,result->managedDepthLayer,1};
            check(r.api.vkCreateImageView(r.device,&view,nullptr,&result->managedDepthView),"vkCreateImageView(native depth/stencil attachment)");
        }else if(depthImage){result->depth=depthImage->image;result->attachmentOwners.push_back(depthImage);}
        result->nativeRenderPass=r.renderPassFor(result->colorFormat,depthFormat,result->samples);
        const VkImageView views[]={colorRenderbuffer?colorRenderbuffer->image.view:result->faceView,
            depthTexture?result->managedDepthView:depthImage?depthImage->image.view:VK_NULL_HANDLE};
        VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};info.renderPass=result->nativeRenderPass;info.attachmentCount=depthFormat!=VK_FORMAT_UNDEFINED?2:1;info.pAttachments=views;
        info.width=result->width;info.height=result->height;info.layers=1;
        check(r.api.vkCreateFramebuffer(r.device,&info,nullptr,&result->framebuffer),"vkCreateFramebuffer(native framebuffer)");
        if(colorTexture)result->pixels.resize(std::size_t(result->width)*result->height*colorPixelBytes(result->colorFormat));
        cached=std::move(result);cachedColor=colorTexture;cachedColorRenderbuffer=colorRenderbuffer;
        cachedDepth=depthImage;cachedDepthTexture=depthTexture;return cached;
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
        switch(depthFormat){case VK_FORMAT_D16_UNORM:case VK_FORMAT_D16_UNORM_S8_UINT:return 16;case VK_FORMAT_X8_D24_UNORM_PACK32:case VK_FORMAT_D24_UNORM_S8_UINT:return 24;case VK_FORMAT_UNDEFINED:case VK_FORMAT_S8_UINT:return 0;default:return 32;}
    }
    const auto fb=std::dynamic_pointer_cast<ManagedFramebufferStorage>(managedTextureCommands->framebufferStorage(handle));
    if(!fb)return 0;const auto depth=fb->depth();if(!depth)return 0;
    const auto format=depth->texture?depth->texture->config.format:depth->renderbuffer&&depth->renderbuffer->image?depth->renderbuffer->image->format:VK_FORMAT_UNDEFINED;
    if(format==VK_FORMAT_UNDEFINED)return 0;
    switch(format){case VK_FORMAT_D16_UNORM:case VK_FORMAT_D16_UNORM_S8_UINT:return 16;case VK_FORMAT_X8_D24_UNORM_PACK32:case VK_FORMAT_D24_UNORM_S8_UINT:return 24;case VK_FORMAT_S8_UINT:return 0;default:return 32;}
}
unsigned managedFramebufferStencilBits(){
    const auto handle=managedTextureCommands->boundFramebuffer(0x8ca9);
    if(handle.isNull())return depthStencilAspects(depthFormat)&VK_IMAGE_ASPECT_STENCIL_BIT?8:0;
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
        next=fb->target();const auto outputs=managedTextureCommands->framebufferDrawBuffers(handle);
        if(outputs.size()>1)throw std::logic_error("Native multiple draw buffers are not implemented");
        managedFramebufferColorOutput=!outputs.empty()&&outputs[0]!=0;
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
static std::shared_ptr<ManagedRenderbufferImage> managedColorRenderbuffer(const GpuTarget& target){
    // A texture target owns a distinct image view for its selected subresource.
    // A renderbuffer already owns the view for its sole subresource.
    if(!target.managedAttachment||target.faceView)return {};
    return std::static_pointer_cast<ManagedRenderbufferImage>(target.attachmentOwners.front());
}
static std::shared_ptr<ManagedRenderbufferImage> managedDepthRenderbuffer(const GpuTarget& target){
    if(!target.managedAttachment||!target.depth.image||target.managedDepthTexture)return {};
    return std::static_pointer_cast<ManagedRenderbufferImage>(target.attachmentOwners[1]);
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
void managedFramebufferBarrier(VkImage image,VkImageAspectFlags aspect,VkImageLayout before,VkImageLayout after,VkAccessFlags source,VkAccessFlags destination,VkPipelineStageFlags sourceStage,VkPipelineStageFlags destinationStage,std::uint32_t mip=0,std::uint32_t layer=0,VkCommandBuffer commands=VK_NULL_HANDLE){
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};barrier.srcAccessMask=source;barrier.dstAccessMask=destination;
    barrier.oldLayout=before;barrier.newLayout=after;barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    barrier.image=image;barrier.subresourceRange={aspect,mip,1,layer,1};
    api.vkCmdPipelineBarrier(commands?commands:commandBuffer,sourceStage,destinationStage,0,0,nullptr,0,nullptr,1,&barrier);
}
void beginManagedFramebufferFrame(bool clearColor,bool clearDepth,const Color& color,HIGH_PRECISION alpha,bool srgb){
    activeDescriptorPool=0;
    for(auto pool:descriptorPools)check(api.vkResetDescriptorPool(device,pool,0),"vkResetDescriptorPool");
    check(api.vkResetCommandBuffer(commandBuffer,0),"vkResetCommandBuffer(native framebuffer)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commandBuffer,&begin),"vkBeginCommandBuffer(native framebuffer)");
    const auto colorRenderbuffer=managedColorRenderbuffer(*active);
    const bool initializeColor=colorRenderbuffer&&!colorRenderbuffer->initialized;
    if(initializeColor)
        managedFramebufferBarrier(active->color.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            0,VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    else if(!colorRenderbuffer)
        managedFramebufferBarrier(active->color.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_ACCESS_SHADER_READ_BIT,VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,active->imageMip,active->imageLayer);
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
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};pass.renderPass=activeRenderPass();pass.framebuffer=active->framebuffer;pass.renderArea.extent={width,height};
    api.vkCmdBeginRenderPass(commandBuffer,&pass,VK_SUBPASS_CONTENTS_INLINE);recording=true;++recordingEpoch;
    if(initializeColor)clearAttachments(true,false,Color(0,0,0),0,false,false);
    if(initializeDepth){
        // Initialize both physical aspects of a packed renderbuffer. Later GL
        // clears and depth/stencil tests only use the attached aspects.
        VkClearAttachment clear{};
        clear.aspectMask=active->managedDepthAspects;
        clear.clearValue.depthStencil={reversedDepth?0.f:1.f,0};
        VkClearRect rectangle{};
        rectangle.rect=pass.renderArea;
        rectangle.layerCount=1;
        api.vkCmdClearAttachments(commandBuffer,1,&clear,1,&rectangle);
    }
    clearAttachments(clearColor&&managedFramebufferColorOutput,clearDepth,color,alpha,srgb);applyViewportAndScissor();
}
void endManagedFramebufferFrame(){
    api.vkCmdEndRenderPass(commandBuffer);
    if(active->depth.image&&active->managedDepthTexture)
        managedFramebufferBarrier(active->depth.image,active->managedDepthAspects,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_ACCESS_SHADER_READ_BIT,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            active->managedDepthMip,active->managedDepthLayer);
    const auto colorRenderbuffer=managedColorRenderbuffer(*active);
    if(!colorRenderbuffer){
        managedFramebufferBarrier(active->color.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,active->imageMip,active->imageLayer);
        VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,active->imageMip,active->imageLayer,1};copy.imageExtent={width,height,1};
        api.vkCmdCopyImageToBuffer(commandBuffer,active->color.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readback.buffer,1,&copy);
        managedFramebufferBarrier(active->color.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_READ_BIT,VK_ACCESS_SHADER_READ_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,active->imageMip,active->imageLayer);
        VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        api.vkCmdPipelineBarrier(commandBuffer,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
    }
    check(api.vkEndCommandBuffer(commandBuffer),"vkEndCommandBuffer(native framebuffer)");recording=false;
    check(api.vkResetFences(device,1,&fence),"vkResetFences(native framebuffer)");VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&commandBuffer;
    check(api.vkQueueSubmit(queue,1,&submit,fence),"vkQueueSubmit(native framebuffer)");targetSubmissionPending=true;
    check(api.vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX),"vkWaitForFences(native framebuffer)");targetSubmissionPending=false;
    if(colorRenderbuffer)colorRenderbuffer->initialized=true;
    else{
        void* mapped=nullptr;check(api.vkMapMemory(device,readback.memory,0,readback.size,0,&mapped),"vkMapMemory(native framebuffer)");
        std::memcpy(active->pixels.data(),mapped,active->pixels.size());api.vkUnmapMemory(device,readback.memory);
    }
    active->initialized=true;
    if(const auto depth=managedDepthRenderbuffer(*active))depth->initialized=true;
    collectRetiredTargets();
}
#include "renderers/vulkan/VulkanManagedDepthResolve.inc"

std::uint32_t blitManagedFramebuffer(const VulkanTextureCommands::Blit& blit){
    constexpr std::uint32_t invalidOperation=0x0502,colorBit=0x4000,depthBit=0x0100,stencilBit=0x0400;
    if(blit.mask&~(colorBit|depthBit|stencilBit))return invalidOperation;
    const bool copyColor=(blit.mask&colorBit)&&
        std::any_of(blit.drawBuffers.begin(),blit.drawBuffers.end(),[](auto buffer){return buffer!=0;});
    VkImageAspectFlags resolveAspects=0;
    if(blit.mask&depthBit)resolveAspects|=VK_IMAGE_ASPECT_DEPTH_BIT;
    if(blit.mask&stencilBit)resolveAspects|=VK_IMAGE_ASPECT_STENCIL_BIT;
    if(!copyColor&&!resolveAspects)return 0;
    if(copyColor&&(blit.readBuffer!=(blit.read?0x8ce0u:0x0405u)||blit.drawBuffers.size()!=1||
        blit.drawBuffers.front()!=(blit.draw?0x8ce0u:0x0405u)))return invalidOperation;

    if(!active)ensureBoundTarget();
    const auto screen=active->managedAttachment?managedScreenTarget:active;
    const auto targetFor=[&](const auto& storage)->std::shared_ptr<GpuTarget>{
        if(!storage)return screen;
        const auto fb=std::dynamic_pointer_cast<ManagedFramebufferStorage>(storage);
        if(!fb||!fb->color())return {};
        if(const auto& color=*fb->color();color.texture&&color.texture->shape.target==0x806f)return {};
        if(const auto* depth=fb->depth();depth&&depth->texture&&depth->texture->shape.target==0x806f)return {};
        for(const auto& [point,attachment]:fb->attachments)
            if(point!=0x8ce0&&point!=0x8d00&&point!=0x8d20)return {};
        return fb->target();
    };
    const auto source=targetFor(blit.read), destination=targetFor(blit.draw);
    if(!source||!destination||destination->samples!=VK_SAMPLE_COUNT_1_BIT)return invalidOperation;
    if(copyColor&&source->color.image==destination->color.image&&source->imageMip==destination->imageMip&&source->imageLayer==destination->imageLayer)
        return invalidOperation;

    const bool resolve=source->samples!=VK_SAMPLE_COUNT_1_BIT;
    const bool linear=blit.filter==0x2601;
    const auto colorType=managedColorType(source->colorFormat);
    if(copyColor&&(colorType!=managedColorType(destination->colorFormat)||(linear&&colorType!=ManagedColorType::NonInteger)))
        return invalidOperation;
    if(copyColor&&resolve&&(linear||!blit.read||!blit.draw||source->colorFormat!=destination->colorFormat||blit.source!=blit.destination))
        return invalidOperation;
    if(resolveAspects&&(!resolve||linear||!blit.read||!blit.draw||blit.source!=blit.destination||
        source->depth.image==destination->depth.image||
        (resolveAspects&source->managedDepthAttachments)!=resolveAspects||
        (resolveAspects&destination->managedDepthAttachments)!=resolveAspects))return invalidOperation;
    const auto coordinates=[](const std::array<int,4>& rect,const GpuTarget& target){
        if(target.managedAttachment)return rect;
        return std::array<int,4>{rect[0],int(target.height)-rect[1],rect[2],int(target.height)-rect[3]};
    };
    auto src=blit.source,dst=blit.destination;
    // Clip the mapped source and destination together. A fractional edge in
    // a scaled copy needs sampling in a draw pass rather than integral VkImageBlit offsets.
    for(int axis=0;axis<2;++axis){
        const double s=src[axis],d=dst[axis],ds=double(src[axis+2])-s,dd=double(dst[axis+2])-d;
        if(ds==0||dd==0)return 0;
        const double sourceSize=axis?source->height:source->width;
        const double destinationSize=axis?destination->height:destination->width;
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
    src=coordinates(src,*source);dst=coordinates(dst,*destination);
    const auto delta=[](const auto& rectangle,int axis){return rectangle[axis+2]-rectangle[axis];};
    const bool copy=source->colorFormat==destination->colorFormat&&delta(src,0)==delta(dst,0)&&delta(src,1)==delta(dst,1);
    if(copyColor&&!copy&&!resolve){
        VkFormatProperties sourceFeatures{},destinationFeatures{};
        api.vkGetPhysicalDeviceFormatProperties(physicalDevice,source->colorFormat,&sourceFeatures);
        api.vkGetPhysicalDeviceFormatProperties(physicalDevice,destination->colorFormat,&destinationFeatures);
        VkFormatFeatureFlags required=VK_FORMAT_FEATURE_BLIT_SRC_BIT;
        if(linear)required|=VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if((sourceFeatures.optimalTilingFeatures&required)!=required||
            !(destinationFeatures.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT))return invalidOperation;
    }

    std::shared_ptr<ManagedDepthResolvePass> depthResolve;
    if(resolveAspects){
        const auto attachment=[](const GpuTarget& target){
            return ManagedDepthResolveAttachment{target.managedDepthTexture?target.managedDepthView:target.depth.view,
                target.managedDepthFormat,target.samples,target.managedDepthAspects,{target.width,target.height}};
        };
        depthResolve=createManagedDepthResolve(attachment(*source),attachment(*destination),resolveAspects);
        if(!depthResolve)return invalidOperation;
    }
    if(recording)endFrame();
    const auto sourceRenderbuffer=copyColor?managedColorRenderbuffer(*source):nullptr;
    const auto destinationRenderbuffer=copyColor?managedColorRenderbuffer(*destination):nullptr;
    Buffer screenReadback{};
    const auto releaseReadback=[this](Buffer* buffer){destroyBuffer(*buffer);};
    std::unique_ptr<Buffer,decltype(releaseReadback)> readbackGuard(&screenReadback,releaseReadback);
    if(copyColor&&!blit.draw)screenReadback=createBuffer(screen->pixels.size(),VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    const auto commandBufferForBlit=textureCommandBuffer;
    check(api.vkResetCommandBuffer(commandBufferForBlit,0),"vkResetCommandBuffer(framebuffer blit)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commandBufferForBlit,&begin),"vkBeginCommandBuffer(framebuffer blit)");
    const auto barrier=[&](const GpuTarget& target,VkImageLayout from,VkImageLayout to,VkAccessFlags srcAccess,VkAccessFlags dstAccess,
                           VkPipelineStageFlags srcStage,VkPipelineStageFlags dstStage){
        managedFramebufferBarrier(target.color.image,VK_IMAGE_ASPECT_COLOR_BIT,from,to,srcAccess,dstAccess,srcStage,dstStage,
            target.imageMip,target.imageLayer,commandBufferForBlit);
    };
    const bool initializeScreen=(!blit.read||!blit.draw)&&!(screen->initializedLayers&1u);
    if(initializeScreen){
        barrier(*screen,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,0,
            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
        managedFramebufferBarrier(screen->depth.image,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            0,VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,0,0,commandBufferForBlit);
        VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        pass.renderPass=renderPassFor(screen->colorFormat);pass.framebuffer=screen->framebuffer;
        pass.renderArea.extent={screen->width,screen->height};
        api.vkCmdBeginRenderPass(commandBufferForBlit,&pass,VK_SUBPASS_CONTENTS_INLINE);
        VkClearAttachment clear[2]{};clear[0].aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;clear[1].aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT;
        clear[1].clearValue.depthStencil.depth=reversedDepth?0.f:1.f;
        VkClearRect rectangle{};rectangle.rect=pass.renderArea;rectangle.layerCount=1;
        api.vkCmdClearAttachments(commandBufferForBlit,2,clear,1,&rectangle);
        api.vkCmdEndRenderPass(commandBufferForBlit);
    }
    constexpr auto shaderStage=VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    constexpr auto attachmentStage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    constexpr auto attachmentAccess=VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    constexpr auto transferStage=VK_PIPELINE_STAGE_TRANSFER_BIT;
    if(copyColor){
    const auto transfer=[&](const GpuTarget& target,const auto& renderbuffer,bool read){
        const auto layout=read?VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        const auto access=read?VK_ACCESS_TRANSFER_READ_BIT:VK_ACCESS_TRANSFER_WRITE_BIT;
        if(renderbuffer&&!renderbuffer->initialized){
            barrier(target,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,0,VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,transferStage);
            const VkClearColorValue zero{};
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            api.vkCmdClearColorImage(commandBufferForBlit,target.color.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&zero,1,&range);
            barrier(target,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,layout,VK_ACCESS_TRANSFER_WRITE_BIT,access,transferStage,transferStage);
        }else if(!target.managedAttachment||renderbuffer){
            barrier(target,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,layout,attachmentAccess,access,attachmentStage,transferStage);
        }else{
            barrier(target,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,layout,VK_ACCESS_SHADER_READ_BIT,access,shaderStage,transferStage);
        }
    };
    transfer(*source,sourceRenderbuffer,true);transfer(*destination,destinationRenderbuffer,false);
    const VkImageSubresourceLayers srcLayers{VK_IMAGE_ASPECT_COLOR_BIT,source->imageMip,source->imageLayer,1};
    const VkImageSubresourceLayers dstLayers{VK_IMAGE_ASPECT_COLOR_BIT,destination->imageMip,destination->imageLayer,1};
    const VkOffset3D srcOffset{std::min(src[0],src[2]),std::min(src[1],src[3]),0};
    const VkOffset3D dstOffset{std::min(dst[0],dst[2]),std::min(dst[1],dst[3]),0};
    const VkExtent3D extent{std::uint32_t(std::abs(delta(src,0))),std::uint32_t(std::abs(delta(src,1))),1};
    constexpr auto readLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,writeLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    if(resolve){
        const VkImageResolve region{srcLayers,srcOffset,dstLayers,dstOffset,extent};
        api.vkCmdResolveImage(commandBufferForBlit,source->color.image,readLayout,destination->color.image,writeLayout,1,&region);
    }else if(copy){
        const VkImageCopy region{srcLayers,srcOffset,dstLayers,dstOffset,extent};
        api.vkCmdCopyImage(commandBufferForBlit,source->color.image,readLayout,destination->color.image,writeLayout,1,&region);
    }else{
        VkImageBlit region{};region.srcSubresource=srcLayers;region.dstSubresource=dstLayers;
        region.srcOffsets[0]={src[0],src[1],0};region.srcOffsets[1]={src[2],src[3],1};
        region.dstOffsets[0]={dst[0],dst[1],0};region.dstOffsets[1]={dst[2],dst[3],1};
        api.vkCmdBlitImage(commandBufferForBlit,source->color.image,readLayout,destination->color.image,writeLayout,1,&region,
            linear?VK_FILTER_LINEAR:VK_FILTER_NEAREST);
    }
    const auto restore=[&](const GpuTarget& target,const auto& renderbuffer,bool read){
        const auto layout=read?readLayout:writeLayout;
        const auto access=read?VK_ACCESS_TRANSFER_READ_BIT:VK_ACCESS_TRANSFER_WRITE_BIT;
        if(!target.managedAttachment||renderbuffer)
            barrier(target,layout,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,access,attachmentAccess,transferStage,attachmentStage);
        else barrier(target,layout,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,access,VK_ACCESS_SHADER_READ_BIT,transferStage,shaderStage);
    };
    restore(*source,sourceRenderbuffer,true);
    if(!blit.draw){
        barrier(*destination,writeLayout,readLayout,VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_TRANSFER_READ_BIT,transferStage,transferStage);
        VkBufferImageCopy copyToHost{};
        copyToHost.imageSubresource=dstLayers;
        copyToHost.imageExtent={screen->width,screen->height,1};
        api.vkCmdCopyImageToBuffer(commandBufferForBlit,destination->color.image,readLayout,screenReadback.buffer,1,&copyToHost);
        VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        api.vkCmdPipelineBarrier(commandBufferForBlit,transferStage,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
        restore(*destination,destinationRenderbuffer,true);
    }else restore(*destination,destinationRenderbuffer,false);
    }
    const auto depthRenderbuffer=[](const GpuTarget& target){
        return target.managedDepthTexture?std::shared_ptr<ManagedRenderbufferImage>{}:
            std::static_pointer_cast<ManagedRenderbufferImage>(target.attachmentOwners[1]);
    };
    std::shared_ptr<ManagedRenderbufferImage> sourceDepthBuffer,destinationDepthBuffer;
    if(depthResolve){
        sourceDepthBuffer=depthRenderbuffer(*source);
        destinationDepthBuffer=depthRenderbuffer(*destination);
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
        prepareDepth(*source,sourceDepthBuffer);
        prepareDepth(*destination,destinationDepthBuffer);
        const VkRect2D area{{std::min(dst[0],dst[2]),std::min(dst[1],dst[3])},
            {std::uint32_t(std::abs(delta(dst,0))),std::uint32_t(std::abs(delta(dst,1)))}};
        recordManagedDepthResolve(commandBufferForBlit,*depthResolve,area);
        const auto restoreDepth=[&](const GpuTarget& target){
            if(target.managedDepthTexture)
                depthBarrier(target,depthLayout,shaderLayout,managedDepthResolveWriteAccess,
                    VK_ACCESS_SHADER_READ_BIT,managedDepthResolveStages,shaderStage);
        };
        restoreDepth(*source);
        restoreDepth(*destination);
    }
    check(api.vkEndCommandBuffer(commandBufferForBlit),"vkEndCommandBuffer(framebuffer blit)");
    check(api.vkResetFences(device,1,&textureFence),"vkResetFences(framebuffer blit)");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&commandBufferForBlit;
    check(api.vkQueueSubmit(queue,1,&submit,textureFence),"vkQueueSubmit(framebuffer blit)");
    check(api.vkWaitForFences(device,1,&textureFence,VK_TRUE,UINT64_MAX),"vkWaitForFences(framebuffer blit)");
    if(sourceRenderbuffer)sourceRenderbuffer->initialized=true;
    if(destinationRenderbuffer)destinationRenderbuffer->initialized=true;
    if(sourceDepthBuffer)sourceDepthBuffer->initialized=true;
    if(destinationDepthBuffer)destinationDepthBuffer->initialized=true;
    if(initializeScreen){screen->initializedLayers|=1u;screen->initialized=true;}
    if(copyColor&&!blit.draw){
        void* mapped=nullptr;
        check(api.vkMapMemory(device,screenReadback.memory,0,screenReadback.size,0,&mapped),"vkMapMemory(framebuffer blit)");
        std::memcpy(screen->pixels.data(),mapped,screen->pixels.size());
        api.vkUnmapMemory(device,screenReadback.memory);
    }
    return 0;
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
