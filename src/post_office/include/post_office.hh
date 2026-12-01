#pragma once

#include "event_notifier.hh"
#include "message_helpers.hh"
#include "mutex.hh"
#include "shared_ptr.hh"

#include <array>
#include <cassert>
#include <cstdint>
#include <etl/vector.h>
#include <functional>
#include <memory>
#include <mutex>
#include <tuple>
#include <vector>

constexpr auto kMaxSubscribersPerMessage = 8;

template <typename Messages>
class PostOffice;

namespace detail
{

// The stored message, independent of the message list
struct RawEnvelope
{
    uint8_t index;
    os::shared_ptr<const void> message;
};

// Shared between the subscriber and the post office, so that a Send in progress can
// outlive the Mailbox
class MailboxImpl
{
public:
    explicit MailboxImpl(IEventNotifier& notifier);

    void Push(RawEnvelope envelope);

    // Receiver only: all messages pushed since the last call, in order. Recycle() must
    // be called when done with them, before calling this again.
    const std::vector<RawEnvelope>& RetrieveAll();

    // Receiver only: frees the retrieved messages
    void Recycle();

    void Notify();
    void Detach();

private:
    os::mutex m_mutex;
    IEventNotifier* m_notifier;

    // Pushed to by the senders, under the lock
    std::vector<RawEnvelope> m_incoming;
    // Swapped with m_incoming by RetrieveAll, and then only touched by the receiver
    std::vector<RawEnvelope> m_retrieved;
};

} // namespace detail


// The receiving end of a subscription. Messages are kept in the order they were sent.
template <typename Messages>
class Mailbox
{
public:
    friend class PostOffice<Messages>;

    class Drainer
    {
    public:
        explicit Drainer(Mailbox& mailbox)
            : m_mailbox(mailbox)
        {
        }

        Drainer(const Drainer&) = delete;
        Drainer& operator=(const Drainer&) = delete;

        ~Drainer()
        {
            auto& impl = *m_mailbox.m_impl;

            for (const auto& raw : impl.RetrieveAll())
            {
                if (auto& handler = m_handlers[raw.index])
                {
                    handler(raw);
                }
            }
            impl.Recycle();
        }

        template <typename T>
        Drainer& On(auto handler)
        {
            using Handler = decltype(handler);
            static_assert(std::is_invocable_v<Handler, os::shared_ptr<const T>> ||
                              std::is_invocable_v<Handler>,
                          "The handler must take the message, or nothing");

            m_handlers[detail::IndexOfImpl<T, Messages>::Get()] =
                [h = std::move(handler)](const detail::RawEnvelope& raw) {
                    if constexpr (std::is_invocable_v<Handler, os::shared_ptr<const T>>)
                    {
                        h(os::static_pointer_cast<const T>(raw.message));
                    }
                    else
                    {
                        h();
                    }
                };
            return *this;
        }

    private:
        Mailbox& m_mailbox;
        std::array<std::function<void(const detail::RawEnvelope&)>, std::tuple_size_v<Messages>>
            m_handlers;
    };


    ~Mailbox()
    {
        m_post_office.Unsubscribe(m_impl);
        // A Send might still hold the impl, but won't notify after this
        m_impl->Detach();
    }

    Mailbox(const Mailbox&) = delete;
    Mailbox& operator=(const Mailbox&) = delete;
    Mailbox(Mailbox&&) = delete;
    Mailbox& operator=(Mailbox&&) = delete;

    // Handles all queued messages, in order, when the returned Drainer goes out of scope.
    // Messages without a handler are dropped. Messages sent while the handlers run are
    // left for the next Collect() (the notifier is triggered for them).
    //
    // Not reentrant: a handler must not Collect() from its own mailbox.
    Drainer Collect()
    {
        return Drainer(*this);
    } // guaranteed copy elision, no move needed

private:
    Mailbox(PostOffice<Messages>& post_office, os::shared_ptr<detail::MailboxImpl> impl)
        : m_post_office(post_office)
        , m_impl(std::move(impl))
    {
    }

    PostOffice<Messages>& m_post_office;
    os::shared_ptr<detail::MailboxImpl> m_impl;
};


// Messages is a std::tuple of all message types
template <typename Messages>
class PostOffice
{
public:
    friend class Mailbox<Messages>;

    /**
     * @brief Subscribe to a set of messages.
     *
     * @tparam MessageTypes the messages (from Messages) to receive
     * @param notifier notified when a message has been put in the mailbox
     * @return the mailbox, which unsubscribes on destruction
     */
    template <typename... MessageTypes>
    std::unique_ptr<Mailbox<Messages>> Subscribe(IEventNotifier& notifier)
    {
        static_assert(sizeof...(MessageTypes) > 0, "Subscribe requires at least one message");

        auto impl = os::make_shared<detail::MailboxImpl>(notifier);

        // Lock context
        {
            std::lock_guard lock(m_mutex);

            (AddSubscriber(IndexOf<MessageTypes>(), impl), ...);
        }

        // Private constructor, so make_unique can't be used
        return std::unique_ptr<Mailbox<Messages>>(new Mailbox<Messages>(*this, std::move(impl)));
    }

    /**
     * @brief Broadcast a message to all subscribers of it.
     *
     * Not callable from an ISR (allocates and locks).
     */
    template <typename MessageType>
    void Send(MessageType message)
    {
        constexpr auto index = IndexOf<MessageType>();

        // A single allocation, freed when the last receiver has dropped it
        os::shared_ptr<const void> p = os::make_shared<const MessageType>(std::move(message));
        etl::vector<os::shared_ptr<detail::MailboxImpl>, kMaxSubscribersPerMessage> receivers;

        // Lock context
        {
            std::lock_guard lock(m_mutex);

            // Push with the lock held, so that all mailboxes see the same order
            for (const auto& mailbox : m_subscribers[index])
            {
                mailbox->Push({index, p});
                receivers.push_back(mailbox);
            }
        }

        // ... but notify without it
        for (const auto& mailbox : receivers)
        {
            mailbox->Notify();
        }
    }

    // Overloaded version for no parameters
    template <typename MessageType>
    void Send()
    {
        Send(MessageType {});
    }

private:
    template <typename T>
    static consteval uint8_t IndexOf()
    {
        return detail::IndexOfImpl<T, Messages>::Get();
    }

    void AddSubscriber(uint8_t index, const os::shared_ptr<detail::MailboxImpl>& impl)
    {
        assert(m_subscribers[index].size() < kMaxSubscribersPerMessage);

        m_subscribers[index].push_back(impl);
    }

    void Unsubscribe(const os::shared_ptr<detail::MailboxImpl>& impl)
    {
        std::lock_guard lock(m_mutex);

        for (auto& subscribers : m_subscribers)
        {
            std::erase(subscribers, impl);
        }
    }

    os::mutex m_mutex;
    std::array<std::vector<os::shared_ptr<detail::MailboxImpl>>, std::tuple_size_v<Messages>>
        m_subscribers;
};
