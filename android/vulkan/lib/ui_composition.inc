/* Included by context.cpp. Logical guest bindings are restored after each operation;
 * ui_pass_rt_/ds_ remember the attachments of the open physical pass. */
namespace {
bool ui_blit_supported(Texture* source, Texture* target) {
    if (!source || !target || !source->image || !target->image || source->samples != 1 || target->samples != 1) return false;
    VkFormatProperties src{}, dst{};
    vk.vkGetPhysicalDeviceFormatProperties(gpu.physical,source->vk_format,&src);
    vk.vkGetPhysicalDeviceFormatProperties(gpu.physical,target->vk_format,&dst);
    return (src.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) &&
           (dst.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT);
}
void ui_failure(const char* reason) {
    std::string key = std::string("ui_") + reason;
    if (first_time(key.c_str())) log("RDVK_UISCALE_FALLBACK reason=%s old_path=1",reason);
}
}

bool Context::ui_blit(Texture* dst, Texture* src, VkImageAspectFlags aspect) {
    if (!ui_blit_supported(src,dst)) return false;
    if (!in_pass_) { settle(src); settle(dst); }
    /* A logical read-only-depth DSV can still have a pending stencil clear.
     * Consume it as a transfer before end_pass can flush it with the legacy
     * read-only load layout. This runs only on the composition copy path. */
    View* clear_view = nullptr;
    PendingClear pending{};
    if (!in_pass_ && dsv_ && !dsv_->texture->ui_attachment && dsv_->read_only_depth && clear_[MAX_RT].stencil) {
        clear_view = dsv_; pending = clear_[MAX_RT]; clear_[MAX_RT] = {};
    }
    end_pass(PE_COPY); cmd_ = gpu.cmd(); settle(src); settle(dst);
    if (clear_view) {
        settle(clear_view->texture);
        auto range = clear_view->range;
        range.aspectMask &= (pending.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) |
                            (pending.stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
        if (range.aspectMask) {
            transition(clear_view->texture,clear_view->range,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,true);
            flush_barriers();
            vk.vkCmdClearDepthStencilImage(cmd_,clear_view->texture->image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                         &pending.value.depthStencil,1,&range);
            use(clear_view->texture);
        }
    }
    transition(src,{src->aspect,0,1,0,1},VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    transition(dst,{dst->aspect,0,1,0,1},VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,true);
    flush_barriers();
    for (VkImageAspectFlags bit : {VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_ASPECT_STENCIL_BIT}) {
        if (!(aspect & bit)) continue;
        VkImageBlit blit{};
        blit.srcSubresource = blit.dstSubresource = {bit,0,0,1};
        blit.srcOffsets[1] = {int32_t(src->width),int32_t(src->height),1};
        blit.dstOffsets[1] = {int32_t(dst->width),int32_t(dst->height),1};
        VkFormatProperties props{}; vk.vkGetPhysicalDeviceFormatProperties(gpu.physical,src->vk_format,&props);
        VkFilter filter = bit == VK_IMAGE_ASPECT_COLOR_BIT && (props.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        vk.vkCmdBlitImage(cmd_,src->image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,dst->image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,filter);
    }
    use(src); use(dst); dst->ui_transfer_serial = gpu.serial(); dirty_ = D_ALL;
    return true;
}

void Context::ui_read(Resource* resource) {
    if (auto* depth_chain = ui_depth_chain(resource)) {
        for (auto& depth : depth_chain->ui_depths) if (depth.source == resource && depth.frame == frames) {
            /* Ownership: frame==frames means high is valid; synced means low
             * also matches it. Reads sync low without discarding high. A real
             * low write invalidates high; a high write dirties low AFTER the
             * operation (its SRV reads may have synchronized the old contents).
             * All view aliases of a source share this state. */
            if (!depth.synced && ui_blit(depth.source,depth.image,depth.source->aspect))
                for (auto& alias : depth_chain->ui_depths) if (alias.source == resource) alias.synced = true;
            break;
        }
    }
    auto* s = ui_chain(resource);
    if (!s || !s->ui_active || s->ui_synced == s->ui_revision) return;
    if (ui_blit(s->back,s->ui_image,VK_IMAGE_ASPECT_COLOR_BIT)) {
        s->ui_synced = s->ui_revision; ++s->ui_back_resolves;
        ui_trace("back_resolve",s->back,false);
    }
}

bool Context::ui_depth_writes(const View* view) const {
    if (!view || !(sample_mask_ & (view->texture->samples == 1 ? 1u : ~0u))) return false;
    const d3d::DEPTH_STENCIL_DESC def{1,1,2,0,0xFF,0xFF,{}, {1,1,1,8}, {1,1,1,8}};
    const auto& d = depth_ ? depth_->desc : def;
    bool depth = (view->texture->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) && !view->read_only_depth &&
        d.DepthEnable && d.DepthWriteMask && d.DepthFunc != 1;
    bool stencil = d.StencilEnable && (view->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
    if (!stencil) return depth;
    auto passes = [&](const d3d::DEPTH_STENCILOP_DESC& f, bool& pass, bool& fail) {
        uint32_t mask = d.StencilReadMask, ref = stencil_ref_ & mask;
        pass = fail = true;
        switch (f.StencilFunc) {
        case 1: pass = false; break;               // NEVER
        case 2: pass = ref < mask; break;         // LESS
        case 3: fail = mask != 0; break;          // EQUAL
        case 4: fail = ref != 0; break;           // LESS_EQUAL
        case 5: pass = ref != 0; break;           // GREATER
        case 6: pass = mask != 0; break;          // NOT_EQUAL
        case 7: fail = ref < mask; break;         // GREATER_EQUAL
        case 8: fail = false; break;              // ALWAYS
        }
    };
    bool front_pass, front_fail, back_pass, back_fail;
    passes(d.FrontFace,front_pass,front_fail); passes(d.BackFace,back_pass,back_fail);
    uint32_t cull = raster_ ? raster_->desc.CullMode : 3;
    bool front = cull != 2, back = cull != 3;
    /* Points and lines use front stencil and ignore polygon culling. A GS or
     * tessellation stage determines the rasterized primitive instead of IA. */
    bool polygon = topology_ != 1 && topology_ != 2 && topology_ != 3 && topology_ != 10 && topology_ != 11;
    const Shader* output = shader_[GS] ? shader_[GS] : shader_[DS];
    if (output) {
        bool known = false, non_polygon = false;
        const auto& words = output->spirv();
        for (size_t i = 5; i < words.size();) {
            uint32_t count = words[i] >> 16;
            if (!count || count > words.size() - i) break;
            if ((words[i] & 0xFFFFu) == 16 && count >= 3) { // OpExecutionMode
                uint32_t mode = words[i+2];
                if (mode == 10 || mode == 25 || mode == 27 || mode == 28) non_polygon = true; // PointMode/Isolines/OutputPoints/OutputLineStrip
                if (mode == 22 || mode == 24 || mode == 29) known = true; // Triangles/Quads/OutputTriangleStrip
            }
            i += count;
        }
        polygon = !non_polygon;
        if (!known && !non_polygon) front = back = true; // unknown output: preserve possible writes
    }
    if (!polygon) { front = true; back = false; }
    if (depth && ((front && front_pass) || (back && back_pass))) return true;
    if (view->read_only_stencil || !d.StencilWriteMask) return false;
    auto writes = [&](const d3d::DEPTH_STENCILOP_DESC& f, bool pass, bool fail) {
        // D3D KEEP=1, NEVER=1, ALWAYS=8. Only reachable stencil ops count.
        if (fail && f.StencilFailOp != 1) return true;
        if (!pass) return false;
        if (d.DepthEnable && d.DepthFunc != 8 && f.StencilDepthFailOp != 1) return true;
        return (!d.DepthEnable || d.DepthFunc != 1) && f.StencilPassOp != 1;
    };
    return (front && writes(d.FrontFace,front_pass,front_fail)) || (back && writes(d.BackFace,back_pass,back_fail));
}
void Context::ui_write(Resource* resource) {
    ui_read(resource);
    if (auto* chain = ui_depth_chain(resource))
        for (auto& alias : chain->ui_depths) if (alias.source == resource) { alias.frame = UINT64_MAX; alias.synced = false; }
}
void Context::ui_drain_depth(SwapChainObject* s) {
    if (!s) return;
    for (auto& depth : s->ui_depths) if (depth.frame != UINT64_MAX && !depth.synced) {
        if (ui_blit(depth.source,depth.image,depth.source->aspect))
            for (auto& alias : s->ui_depths) if (alias.source == depth.source) alias.synced = true;
    }
}
void Context::ui_fallback(SwapChainObject* s, const char* reason) {
    if (!s) return;
    if (reason) ui_failure(reason);
    if (s->ui_active) {
        ui_read(s->back);
        ui_drain_depth(s);
        s->ui_active = false;
    }
    s->ui_blocked = true;
}

View* Context::ui_depth_view(SwapChainObject* s, View* source) {
    if (!source) return nullptr;
    if (source->resource->ui_depth_owner && source->resource->ui_depth_owner != s) return nullptr;
    if (source->texture->samples != 1 || source->range.levelCount != 1 || source->range.layerCount != 1 ||
        source->range.baseMipLevel || source->range.baseArrayLayer || source->width != s->width || source->height != s->height) return nullptr;
    VkFormatProperties support{};
    vk.vkGetPhysicalDeviceFormatProperties(gpu.physical,source->texture->vk_format,&support);
    const auto needed = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    if ((support.optimalTilingFeatures & needed) != needed) return nullptr;
    SwapChainObject::UiDepth* entry = nullptr;
    for (auto& depth : s->ui_depths) if (depth.source == source->texture && depth.view->format == source->format &&
        depth.view->read_only_depth == source->read_only_depth && depth.view->read_only_stencil == source->read_only_stencil) { entry = &depth; break; }
    if (!entry) {
        /* Bound the cache; a guest creating transient depth images cannot grow it indefinitely. */
        if (s->ui_depths.size() >= 8) {
            for (auto it = s->ui_depths.begin(); it != s->ui_depths.end();) {
                if (it->frame == frames) { ++it; continue; }
                it->source->ui_depth_owner = nullptr;
                release(it->view); release(it->image); release(it->source);
                it = s->ui_depths.erase(it);
            }
            if (s->ui_depths.size() >= 8) return nullptr;
        }
        Texture* image = nullptr;
        uint64_t initialized = UINT64_MAX;
        bool synced = false;
        for (auto& depth : s->ui_depths) if (depth.source == source->texture) {
            image = depth.image; initialized = depth.frame; synced = depth.synced; add_ref(image); break;
        }
        if (!image) image = ui_attachment(s->ui_width,s->ui_height,source->texture->dxgi,source->texture->vk_format,source->texture->aspect);
        auto* view = ui_attachment_view(image,Kind::Dsv,source->dxgi,source->format,source->read_only_depth,source->read_only_stencil);
        if (!view) { release(image); return nullptr; }
        add_ref(source->texture);
        source->texture->ui_depth_owner = s;
        changed_spaces |= all_stage_cb << 2;   /* prepare_draw: from now on ui_read looks at it for every draw */
        s->ui_depths.push_back({source->texture,image,view,initialized,ui_blit_supported(source->texture,image),synced}); entry = &s->ui_depths.back();
    }
    bool can_copy = entry->can_blit;
    /* A zero stencil cannot stand in for an existing EQUAL/INCR mask. Only
     * redirect when both directions can preserve the original depth/stencil. */
    if (!can_copy || !ui_blit_supported(entry->image,source->texture)) return nullptr;
    if (entry->frame != frames) {
        if (!ui_blit(entry->image,source->texture,source->texture->aspect)) return nullptr;
        for (auto& depth : s->ui_depths) if (depth.source == source->texture) { depth.frame = frames; depth.synced = true; }
    }
    return entry->view;
}

void Context::ui_clear_depth_alias(View* source, uint32_t flags, float depth, uint8_t stencil) {
    if (!source || !(flags & 3) || source->range.baseMipLevel || source->range.baseArrayLayer ||
        !source->range.levelCount || !source->range.layerCount) return;
    auto* s = ui_depth_chain(source->resource);
    if (!s) return;
    /* The ordinary scoped clear covers the currently bound high-size DSV. A
     * clear issued with an intermediate target bound must also update its alias. */
    if (dsv_ == source && rt_count_ == 1 && rtv_[0] && ui_chain(rtv_[0]->resource) == s) return;
    Texture* image = nullptr;
    for (auto& entry : s->ui_depths) if (entry.source == source->texture && entry.frame == frames) { image = entry.image; break; }
    if (!image) return;
    VkImageAspectFlags aspect = ((flags & 1) ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | ((flags & 2) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
    aspect &= image->aspect;
    if (!aspect) return;
    end_pass(PE_CLEAR_DSV); cmd_ = gpu.cmd(); settle(image);
    transition(image,{image->aspect,0,1,0,1},VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,true);
    flush_barriers(); VkClearDepthStencilValue value{depth,stencil};
    VkImageSubresourceRange range{aspect,0,1,0,1};
    vk.vkCmdClearDepthStencilImage(cmd_,image->image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&value,1,&range);
    use(image);
    for (auto& entry : s->ui_depths) if (entry.source == source->texture) entry.synced = false;
    ui_trace("clear_depth_alias",s->back,true);
}

bool Context::ui_prepare(SwapChainObject* s, View* color, View* depth, bool full_clear) {
    if (s->ui_blocked || !s->ui_percent || !ui_hook_state()) return false;
    int nw = s->ui_native_width, nh = s->ui_native_height;
    if (nw <= 0 || nh <= 0) { ui_fallback(s,"native_extent"); return false; }
    uint32_t w = prey_ui_extent(nw,s->width,s->ui_percent), h = prey_ui_extent(nh,s->height,s->ui_percent);
    if (w == s->width && h == s->height) { ui_read(s->back); ui_drain_depth(s); if (s->ui_image) ui_release(s); return false; }
    if (!color || s->back->samples != 1 || color->range.baseMipLevel || color->range.baseArrayLayer ||
        color->range.levelCount != 1 || color->range.layerCount != 1) { ui_fallback(s,"backbuffer_view"); return false; }
    if (s->ui_image && (w != s->ui_width || h != s->ui_height)) {
        ui_read(s->back); ui_drain_depth(s); end_pass(PE_TARGETS); ui_release(s);
    }
    if (!s->ui_image) {
        s->ui_image = ui_attachment(w,h,s->back->dxgi,s->back->vk_format,VK_IMAGE_ASPECT_COLOR_BIT);
        s->ui_width = w; s->ui_height = h;
        /* Bidirectional blits are a precondition: every later backbuffer read has a low-size copy. */
        if (!s->ui_image || !ui_blit_supported(s->back,s->ui_image) || !ui_blit_supported(s->ui_image,s->back)) {
            ui_release(s); ui_fallback(s,"composition_allocation_or_blit"); return false;
        }
    }
    if (!s->ui_views.count(color->dxgi)) {
        auto* view = ui_attachment_view(s->ui_image,Kind::Rtv,color->dxgi,color->format);
        if (!view) { ui_fallback(s,"composition_view"); return false; }
        s->ui_views[color->dxgi] = view;
    }
    if (depth && !ui_depth_view(s,depth)) { ui_fallback(s,"depth_stencil"); return false; }
    if (!s->ui_active) {
        /* A full RTV clear overwrites every pixel; a new/undefined scene need
         * not be sampled before that clear. */
        if (!full_clear && !ui_resolve_scene(s)) { ui_fallback(s,"spatial_pass"); return false; }
        s->ui_active = true; if (!full_clear) ++s->ui_resolves; ++s->ui_revision;
        if (!full_clear && s->ui_trace) log("RDVK_UITRACE frame=%llu op=scene_resolve source=%ux%u target=%ux%u upscaler=%d flag=%u",
            (unsigned long long)frames,s->width,s->height,s->ui_width,s->ui_height,s->upscaler,ui_scope_get().flags);
    }
    return true;
}

Context::UiOperation::UiOperation(Context& context, const char* operation, View** explicit_view, const uint32_t* depth_clear) : c(context) {
    if (!ui_enabled.load(std::memory_order_relaxed)) return;
    engaged = true; ds = c.dsv_; viewport = c.viewport_; scissor = c.scissor_;
    std::copy(c.rtv_,c.rtv_+MAX_RT,rt);
    PreyUiScope scope = ui_scope_get();
    View* color = c.rt_count_ ? rt[0] : nullptr;
    auto* chain = color ? ui_chain(color->resource) : nullptr;
    if (!chain) for (uint32_t i = 1; i < c.rt_count_; ++i)
        if (rt[i] && (chain = ui_chain(rt[i]->resource))) { color = rt[i]; break; }
    auto* explicit_chain = explicit_view && *explicit_view ? ui_chain((*explicit_view)->resource) : nullptr;
    if (explicit_chain) { chain = explicit_chain; color = *explicit_view; }
    draw = !explicit_view;
    uint32_t clear_flags = depth_clear ? *depth_clear : 0;
    depth_write = draw ? c.ui_depth_writes(ds) : ds && *explicit_view == ds &&
        (((clear_flags & 1) && (ds->texture->aspect & VK_IMAGE_ASPECT_DEPTH_BIT)) ||
         ((clear_flags & 2) && (ds->texture->aspect & VK_IMAGE_ASPECT_STENCIL_BIT)));
    /* An explicit clear affects its view, never an unrelated bound target.
     * Depth-only clears remain low-size until the first color operation. */
    if (explicit_view && !explicit_chain && (!chain || !chain->ui_active || *explicit_view != ds)) return;
    if (chain) {
        c.ui_poll(chain);
        if (!chain->ui_percent ||
            (prey_ui_extent(chain->ui_native_width,chain->width,chain->ui_percent) == chain->width &&
             prey_ui_extent(chain->ui_native_height,chain->height,chain->ui_percent) == chain->height)) return;
    }
    /* The lockless HUD route can bypass the guest entry wrappers. Recognize
     * the two observed Scaleform pairs: texture art comes before glyphs and
     * stencil writes, so waiting for A8 text leaves those first draws coarse.
     * Both require one backbuffer target and disabled depth testing. */
    if (draw && chain && c.rt_count_ == 1 && !(scope.flags & (PREY_UI_ACTIVE|PREY_UI_FALLBACK)) &&
        c.depth_ && !c.depth_->desc.DepthEnable && c.shader_[0] && c.shader_[PS] &&
        c.stage_[PS].srv[0]) {
        uint32_t format = c.stage_[PS].srv[0]->dxgi;
        bool glyph = c.shader_[0]->hash == UINT64_C(0x6b75d1320d0162d9) &&
            c.shader_[PS]->hash == UINT64_C(0xb7ce9a2163ba804e) && format == 65;
        bool art = c.shader_[0]->hash == UINT64_C(0x2c6a40cbfe41ac6c) &&
            c.shader_[PS]->hash == UINT64_C(0x7151c1a791f14ebe) && (format == 28 || format == 77);
        if (glyph || art) {
            scope = {PREY_UI_ACTIVE,chain->width,chain->height,chain->width,chain->height};
            if (glyph && first_time("ui_glyph_scope")) log("RDVK_UISCALE_SCOPE source=verified_scaleform_glyph atlas=A8");
            if (art && first_time("ui_art_scope")) log("RDVK_UISCALE_SCOPE source=verified_scaleform_art format=%u",format);
        }
    }
    if (chain) {
        c.ui_poll(chain);
        if (scope.flags & PREY_UI_FALLBACK) c.ui_fallback(chain,nullptr);
        if (draw && (scope.flags & PREY_UI_ACTIVE)) ++chain->ui_flagged;
        if (!chain->ui_percent && chain->ui_active) {
            c.ui_read(chain->back); chain->ui_active = false;
        }
        for (auto* uav : c.uav_gfx_)
            if (uav && ui_chain(uav->resource) == chain) { c.ui_fallback(chain,"graphics_uav"); break; }
        bool eligible = c.rt_count_ <= 1 && (!rt[0] || ui_chain(rt[0]->resource) == chain);
        if (!eligible && chain->ui_active) c.ui_fallback(chain,"multiple_targets");
        if (eligible && ((scope.flags & PREY_UI_ACTIVE) || chain->ui_active))
            c.ui_prepare(chain,color,rt[0] && ui_chain(rt[0]->resource) == chain ? ds : nullptr,explicit_chain && !strcmp(operation,"clear"));
        /* An explicit clear can name a different sRGB/UNORM view from the one
         * bound by OMSetRenderTargets. Both aliases must exist before mapping. */
        if (eligible && chain->ui_active && rt[0] && rt[0] != color && !chain->ui_views.count(rt[0]->dxgi))
            c.ui_prepare(chain,rt[0],ds);
        if (chain->ui_active && eligible) {
            if (rt[0] && ui_chain(rt[0]->resource) == chain) c.rtv_[0] = chain->ui_views.at(rt[0]->dxgi);
            if (ds) c.dsv_ = c.ui_depth_view(chain,ds);
            if (explicit_view && *explicit_view) {
                if (explicit_chain) *explicit_view = chain->ui_views.at((*explicit_view)->dxgi);
                else if (*explicit_view == ds) *explicit_view = c.dsv_;
            }
            mapped = true;
            if (draw) ++chain->ui_redirected;
            ++chain->ui_revision;
        }
    } else if ((scope.flags & PREY_UI_ACTIVE) && color && color->width == scope.render_width && color->height == scope.render_height) {
        if (first_time("ui_intermediate")) log("RDVK_UISCALE_LIMIT intermediate_fullscreen=1 target=%p size=%ux%u ps=%016llx resolution=render",
            static_cast<void*>(color->texture),color->width,color->height,(unsigned long long)(c.shader_[PS] ? c.shader_[PS]->hash : 0));
    }
    if (ds && !mapped && ui_depth_chain(ds->resource)) c.ui_read(ds->resource);
    /* Coordinates carry their own provenance: a post effect may inherit a viewport
     * recorded by a movie, or may explicitly replace it after the movie scope ends. */
    uint32_t to_w = c.rt_count_ && c.rtv_[0] ? c.rtv_[0]->width : c.dsv_ ? c.dsv_->width : 0;
    uint32_t to_h = c.rt_count_ && c.rtv_[0] ? c.rtv_[0]->height : c.dsv_ ? c.dsv_->height : 0;
    auto extent = [&](PreyUiScope tag, bool horizontal) {
        if (tag.flags & PREY_UI_VIEWPORT) return horizontal ? tag.width : tag.height;
        return chain ? (horizontal ? chain->width : chain->height) : to_w;
    };
    bool scaled = false;
    if (to_w && to_h && (chain || ((scope.flags & PREY_UI_VIEWPORT) && to_w == scope.render_width && to_h == scope.render_height))) {
        uint32_t from_w = extent(c.viewport_scope_,true), from_h = extent(c.viewport_scope_,false);
        if (!(c.viewport_scope_.flags & PREY_UI_VIEWPORT) && !chain) { from_w = to_w; from_h = to_h; }
        if (c.viewport_set_ && from_w && from_h && (from_w != to_w || from_h != to_h)) {
            c.viewport_.TopLeftX *= float(to_w)/from_w; c.viewport_.Width *= float(to_w)/from_w;
            c.viewport_.TopLeftY *= float(to_h)/from_h; c.viewport_.Height *= float(to_h)/from_h;
            scaled = true;
        }
        from_w = extent(c.scissor_scope_,true); from_h = extent(c.scissor_scope_,false);
        if (!(c.scissor_scope_.flags & PREY_UI_VIEWPORT) && !chain) { from_w = to_w; from_h = to_h; }
        if (c.scissor_set_ && from_w && from_h && (from_w != to_w || from_h != to_h)) {
            c.scissor_ = {prey_ui_coord(scissor.left,to_w,from_w,0),prey_ui_coord(scissor.top,to_h,from_h,0),
                          prey_ui_coord(scissor.right,to_w,from_w,1),prey_ui_coord(scissor.bottom,to_h,from_h,1)};
            scaled = true;
        }
    }
    if (draw && scaled && chain) ++chain->ui_scaled;
    if (mapped || scaled) c.dirty_ |= D_VIEWPORT | D_SCISSOR | D_DEPTH;
    bool same = c.ui_pass_ds_ == c.dsv_;
    for (uint32_t i = 0; i < MAX_RT; ++i) same &= c.ui_pass_rt_[i] == c.rtv_[i];
    if (c.in_pass_ && !same) { c.end_pass(PE_TARGETS); c.dirty_ = D_ALL; }
    if (chain) c.ui_trace(operation,chain->back,true);
}
Context::UiOperation::~UiOperation() {
    if (!engaged) return;
    /* Materialize folded clears under their effective bindings before restoring the
     * guest state. Keep this pass open: subsequent UI draws reuse its stencil/colour. */
    if (mapped && !c.in_pass_) {
        bool pending = false;
        for (auto& clear : c.clear_) pending |= clear.color || clear.depth || clear.stencil;
        if (pending) c.begin_pass(true);
    }
    /* Pipeline misses emit no draw. Synchronize before the operation, then
     * invalidate only after an emitted write (clears always execute). */
    if (depth_write && ds && (!draw || emitted))
        if (auto* chain = ui_depth_chain(ds->resource))
            for (auto& alias : chain->ui_depths) if (alias.source == ds->texture) {
                if (!mapped) alias.frame = UINT64_MAX;
                alias.synced = false;
            }
    std::copy(rt,rt+MAX_RT,c.rtv_); c.dsv_ = ds;
    if (memcmp(&viewport,&c.viewport_,sizeof viewport) || memcmp(&scissor,&c.scissor_,sizeof scissor))
        c.dirty_ |= D_VIEWPORT | D_SCISSOR;
    c.viewport_ = viewport; c.scissor_ = scissor;
}

bool Context::ui_copy(Resource* dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z,
                      Resource* src, uint32_t src_sub, const d3d::BOX* box) {
    if (ui_depth_chain(dst)) ui_write(dst);
    auto* chain = ui_chain(dst);
    if (!chain || !chain->ui_active) return false;
    if (!src || src->kind != Kind::Texture2D || dst_sub || src_sub || z) { ui_fallback(chain,"copy_subresource"); return false; }
    auto* source = static_cast<Texture*>(src);
    if (!ui_blit_supported(source,chain->ui_image) || source->aspect != VK_IMAGE_ASPECT_COLOR_BIT ||
        source->usage == d3d::USAGE_STAGING || source->upload_format().block != 1 || source->vk_format != chain->ui_image->vk_format) {
        ui_fallback(chain,"copy_format"); return false;
    }
    if (box && (box->right <= box->left || box->bottom <= box->top || box->back <= box->front)) return true;
    VkOffset3D begin = box ? VkOffset3D{int32_t(box->left),int32_t(box->top),int32_t(box->front)} : VkOffset3D{};
    VkExtent3D size = box ? VkExtent3D{box->right-box->left,box->bottom-box->top,box->back-box->front} : VkExtent3D{source->width,source->height,1};
    VkOffset3D target{int32_t(x),int32_t(y),0};
    if (begin.x < 0 || begin.y < 0 || uint32_t(begin.x) >= source->width || uint32_t(begin.y) >= source->height ||
        x >= chain->width || y >= chain->height || !size.width || !size.height || !size.depth) {
        ui_fallback(chain,"copy_bounds"); return true; /* D3D11 drops invalid copies. */
    }
    size.width = std::min({size.width,source->width-uint32_t(begin.x),chain->width-x});
    size.height = std::min({size.height,source->height-uint32_t(begin.y),chain->height-y});
    if (!guard_copy("ui_copy",copy_span(source),0,copy_span(chain->back),0,begin,target,size)) return true;
    if (begin.z || size.depth != 1) { ui_fallback(chain,"copy_volume"); return false; }
    end_pass(PE_COPY); cmd_ = gpu.cmd(); settle(source); settle(chain->ui_image);
    transition(source,{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1},VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    transition(chain->ui_image,{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1},VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,true);
    flush_barriers();
    VkImageBlit blit{}; blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
    blit.srcOffsets[0] = begin; blit.srcOffsets[1] = {begin.x+int32_t(size.width),begin.y+int32_t(size.height),1};
    blit.dstOffsets[0] = {prey_ui_coord(target.x,chain->ui_width,chain->width,0),prey_ui_coord(target.y,chain->ui_height,chain->height,0),0};
    blit.dstOffsets[1] = {prey_ui_coord(target.x+int32_t(size.width),chain->ui_width,chain->width,1),
                         prey_ui_coord(target.y+int32_t(size.height),chain->ui_height,chain->height,1),1};
    if (blit.dstOffsets[0].x >= blit.dstOffsets[1].x || blit.dstOffsets[0].y >= blit.dstOffsets[1].y) return true;
    VkFormatProperties props{}; vk.vkGetPhysicalDeviceFormatProperties(gpu.physical,source->vk_format,&props);
    bool cropped = begin.x || begin.y || size.width != source->width || size.height != source->height;
    VkFilter filter = !cropped && (props.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    vk.vkCmdBlitImage(cmd_,source->image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,chain->ui_image->image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,filter);
    use(source); use(chain->ui_image); ++chain->ui_revision; return true;
}

void Context::ui_poll(SwapChainObject* s) {
    if (s->ui_poll_frame != frames) {
        s->ui_poll_frame = frames;
        s->ui_percent = ui_percent();
        ui_native_size(s->ui_native_width,s->ui_native_height);
        std::string request = property("debug.prey.ui_trace");
        if (request != s->ui_trace_property) {
            s->ui_trace_property = request;
            s->ui_trace = uint32_t(std::clamp(atoi(request.c_str()),0,1000));
        }
    }
}

void Context::ui_trace(const char* operation, Resource* resource, bool write) {
    if (!ui_enabled.load(std::memory_order_relaxed)) return;
    auto* s = ui_chain(resource); if (!s) return;
    ui_poll(s);
    if (!s->ui_trace) return;
    auto flag = ui_scope_get();
    d3d::RENDER_TARGET_BLEND_DESC blend{};
    if (blend_) blend = blend_->desc.RenderTarget[0];
    else { blend.SrcBlend = blend.SrcBlendAlpha = 2; blend.DestBlend = blend.DestBlendAlpha = 1; blend.RenderTargetWriteMask = 15; }
    log("RDVK_UITRACE frame=%llu op=%s write=%d ps=%016llx target=%ux%u viewport=%.2f,%.2f,%.2f,%.2f scissor=%d,%d,%d,%d blend=%u:%u/%u:%u/%u:wm%x blend_key=%016llx flag=%u active=%d",
        (unsigned long long)frames,operation,int(write),(unsigned long long)(shader_[PS] ? shader_[PS]->hash : 0),
        write && s->ui_active ? s->ui_width : s->width,write && s->ui_active ? s->ui_height : s->height,
        double(viewport_.TopLeftX),double(viewport_.TopLeftY),double(viewport_.Width),double(viewport_.Height),
        scissor_.left,scissor_.top,scissor_.right,scissor_.bottom,blend.BlendEnable,blend.SrcBlend,blend.DestBlend,
        blend.SrcBlendAlpha,blend.DestBlendAlpha,blend.RenderTargetWriteMask,(unsigned long long)(blend_ ? blend_->key : 0),flag.flags,int(s->ui_active));
}
void Context::ui_frame_end(SwapChainObject* s) {
    if (!s) return;
    if (!ui_enabled.load(std::memory_order_relaxed) && !s->ui_image) return;
    /* present() has advanced frames and submitted the displayed frame. Queue
     * each depth alias back before the next frame can read/write its logical
     * texture; no active composition will otherwise identify it next frame. */
    if (s->ui_active) for (auto& depth : s->ui_depths) if (depth.frame != UINT64_MAX && depth.frame+1 == frames) {
        if (!depth.synced) ui_blit(depth.source,depth.image,depth.source->aspect);
        for (auto& alias : s->ui_depths) if (alias.source == depth.source) { alias.frame = UINT64_MAX; alias.synced = true; }
    }
    timespec stamp; clock_gettime(CLOCK_MONOTONIC,&stamp);
    uint64_t ns = uint64_t(stamp.tv_sec)*1000000000ull+uint64_t(stamp.tv_nsec);
    if (!s->ui_log_ns) s->ui_log_ns = ns;
    if (ns-s->ui_log_ns >= 10000000000ull) {
        log("RDVK_UISCALE_STATS flagged=%llu redirected=%llu scaled=%llu resolves=%llu back_resolves=%llu",
            (unsigned long long)s->ui_flagged,(unsigned long long)s->ui_redirected,(unsigned long long)s->ui_scaled,
            (unsigned long long)s->ui_resolves,(unsigned long long)s->ui_back_resolves);
        s->ui_flagged = s->ui_redirected = s->ui_scaled = s->ui_resolves = s->ui_back_resolves = 0; s->ui_log_ns = ns;
    }
    if (s->ui_trace) --s->ui_trace;
    s->ui_active = false; s->ui_blocked = false;
}
