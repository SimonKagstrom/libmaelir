#pragma once

#include <functional>
#include <initializer_list>
#include <lvgl.h>

class LvEventListener
{
public:
    LvEventListener() = delete;

    static void Create(lv_obj_t* obj, lv_event_code_t event, std::function<void(lv_event_t*)> cb)
    {
        // Deleted when the parent is removed
        (void)new LvEventListener(obj, {event}, std::move(cb));
    }

    /** As above, but one callback (and its captured state) for several events */
    static void Create(lv_obj_t* obj,
                       std::initializer_list<lv_event_code_t> events,
                       std::function<void(lv_event_t*)> cb)
    {
        // Deleted when the parent is removed
        (void)new LvEventListener(obj, events, std::move(cb));
    }

private:
    LvEventListener(lv_obj_t* obj,
                    std::initializer_list<lv_event_code_t> events,
                    std::function<void(lv_event_t*)> cb)
        : m_cb(std::move(cb))
    {
        for (auto event : events)
        {
            lv_obj_add_event_cb(obj, EventHandler, event, this);
        }

        // Delete this when the object is deleted
        lv_obj_add_event_cb(
            obj,
            [](lv_event_t* e) {
                auto p = reinterpret_cast<LvEventListener*>(lv_event_get_user_data(e));
                delete p;
            },
            LV_EVENT_DELETE,
            this);
    }

    static void EventHandler(lv_event_t* e)
    {
        auto p = reinterpret_cast<LvEventListener*>(lv_event_get_user_data(e));
        p->m_cb(e);
    }

    std::function<void(lv_event_t*)> m_cb;
};
