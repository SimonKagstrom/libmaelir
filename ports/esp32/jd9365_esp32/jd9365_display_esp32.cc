#include "jd9365_display_esp32.hh"

#include <esp_heap_caps.h>
#include <esp_idf_version.h>
#include <esp_lcd_panel_ops.h>

namespace
{

hal::DisplayExtents
GetExtents(const esp_lcd_panel_dev_config_t& panel_config)
{
    auto vendor_config = static_cast<const jd9365_vendor_config_t*>(panel_config.vendor_config);
    const auto& timing = vendor_config->mipi_config.dpi_config->video_timing;

    return {static_cast<uint16_t>(timing.h_size), static_cast<uint16_t>(timing.v_size)};
}

} // namespace

DisplayJd9365::DisplayJd9365(esp_lcd_panel_io_handle_t io_handle,
                             const esp_lcd_panel_dev_config_t& panel_config)
    : m_extents(GetExtents(panel_config))
{
    ESP_ERROR_CHECK(esp_lcd_new_panel_jd9365(io_handle, &panel_config, &m_panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(m_panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(m_panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(m_panel_handle, true));


    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(
        m_panel_handle, 2, (void**)&m_frame_buffers[0], (void**)&m_frame_buffers[1]));
    // An extra once for the rotation buffer
    m_frame_buffers[2] = reinterpret_cast<uint16_t*>(
        heap_caps_aligned_calloc(CONFIG_CACHE_L2_CACHE_LINE_SIZE,
                                 1,
                                 m_extents.width * m_extents.height * sizeof(uint16_t),
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_CACHE_ALIGNED));

    esp_lcd_dpi_panel_event_callbacks_t callbacks = {};
    auto on_frame_buf_complete =
        [](esp_lcd_panel_handle_t panel, esp_lcd_dpi_panel_event_data_t* edata, void* user_ctx) {
            auto p = static_cast<DisplayJd9365*>(user_ctx);
            p->OnVsync();
            return false;
        };
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 1, 0)
    callbacks.on_frame_buf_complete = on_frame_buf_complete;
#else
    callbacks.on_refresh_done = on_frame_buf_complete;
#endif

    ESP_ERROR_CHECK(esp_lcd_dpi_panel_register_event_callbacks(m_panel_handle, &callbacks, this));

    esp_lcd_dpi_panel_enable_dma2d(m_panel_handle);
}


uint16_t*
DisplayJd9365::GetFrameBuffer(hal::IDisplay::Owner owner)
{
    if (owner == hal::IDisplay::Owner::kRotationBuffer)
    {
        return m_frame_buffers[2];
    }
    else if (owner == hal::IDisplay::Owner::kHardware)
    {
        return m_frame_buffers[!m_current_update_frame];
    }

    // Software owner
    return m_frame_buffers[m_current_update_frame];
}

void
DisplayJd9365::Flip()
{
    // If the last esp_lcd_panel_draw_bitmap arg is a frame buffer allocated in PSRAM,
    // then esp_lcd_panel_draw_bitmap does not make a copy but switches to this frame buffer
    esp_lcd_panel_draw_bitmap(m_panel_handle,
                              0,
                              0,
                              m_extents.width,
                              m_extents.height,
                              m_frame_buffers[m_current_update_frame]);
    m_current_update_frame = !m_current_update_frame;
    m_flip_requested = true;
    m_vsync_done.acquire();
}

void
DisplayJd9365::SetActive(bool active)
{
}

void
DisplayJd9365::OnVsync()
{
    if (m_flip_requested)
    {
        m_flip_requested = false;
        m_vsync_done.release_from_isr();
    }
}
