#pragma once

#include "event_notifier.hh"
#include "message_helpers.hh"
#include "mutex.hh"
#include "shared_ptr.hh"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <etl/vector.h>
#include <memory>
#include <mutex>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

constexpr auto kMaxSubscribersPerMessage = 8;

template <typename Messages>
class PostOffice;

namespace detail
{

// Trivially copyable messages up to this size are stored in the envelope, without allocation
constexpr std::size_t kInlineMessageSize = 7;

template <typename T>
constexpr bool kIsInlineMessage =
    sizeof(T) <= kInlineMessageSize && std::is_trivially_copyable_v<T>;

// The stored message, independent of the message list. Copied to each receiving mailbox.
class RawEnvelope
{
public:
    template <typename T>
    static RawEnvelope Create(uint8_t index, T message)
    {
        RawEnvelope out;

        out.m_index = index;
        if constexpr (kIsInlineMessage<T>)
        {
            std::ranges::copy(std::bit_cast<std::array<std::byte, sizeof(T)>>(message),
                              out.m_inline.begin());
        }
        else
        {
            // A single allocation, freed when the last receiver has dropped it
            out.m_shared = os::make_shared<const T>(std::move(message));
        }

        return out;
    }

    uint8_t Index() const
    {
        return m_index;
    }

    // The message, of the type given to Create. Inline messages are returned as a copy.
    template <typename T>
    decltype(auto) Get() const
    {
        if constexpr (kIsInlineMessage<T>)
        {
            std::array<std::byte, sizeof(T)> bytes;

            std::copy_n(m_inline.begin(), sizeof(T), bytes.begin());
            return std::bit_cast<T>(bytes);
        }
        else
        {
            return *static_cast<const T*>(m_shared.get());
        }
    }

    // As Get, but shared. Allocates for inline messages.
    template <typename T>
    os::shared_ptr<const T> Shared() const
    {
        if constexpr (kIsInlineMessage<T>)
        {
            return os::make_shared<const T>(Get<T>());
        }
        else
        {
            return os::static_pointer_cast<const T>(m_shared);
        }
    }

private:
    RawEnvelope() = default;

    // Null for inline messages
    os::shared_ptr<const void> m_shared;
    uint8_t m_index {0};
    std::array<std::byte, kInlineMessageSize> m_inline {};
};

// The index and the inline message fill the pointer alignment slot
static_assert(sizeof(RawEnvelope) == sizeof(os::shared_ptr<const void>) + 1 + kInlineMessageSize);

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

    // A handler of messages of type T, from Drainer::On()
    template <typename T, typename Handler>
    class MessageHandler
    {
    public:
        static constexpr uint8_t kIndex = detail::IndexOfImpl<T, Messages>::Get();

        explicit MessageHandler(Handler handler)
            : m_handler(std::move(handler))
        {
        }

        void operator()(const detail::RawEnvelope& raw)
        {
            if constexpr (kTakesNothing)
            {
                m_handler();
            }
            else if constexpr (kTakesShared)
            {
                m_handler(raw.Shared<T>());
            }
            else
            {
                m_handler(raw.Get<T>());
            }
        }

    private:
        static constexpr auto kTakesNothing = std::is_invocable_v<Handler>;
        static constexpr auto kTakesShared = std::is_invocable_v<Handler, os::shared_ptr<const T>>;
        // Short-circuit, so that a generic handler isn't instantiated with const T&
        static_assert(std::disjunction_v<std::bool_constant<kTakesNothing || kTakesShared>,
                                         std::is_invocable<Handler, const T&>>,
                      "The handler must take the message, or nothing");

        Handler m_handler;
    };

    /**
     * Holds the handlers (MessageHandler) by value, so there's no allocation or type erasure. Each
     * On() moves them to a new Drainer, and the last one handles the messages on destruction.
     */
    template <typename... Handlers>
    class Drainer
    {
    public:
        explicit Drainer(Mailbox& mailbox, std::tuple<Handlers...> handlers = {})
            : m_mailbox(&mailbox)
            , m_handlers(std::move(handlers))
        {
        }

        Drainer(const Drainer&) = delete;
        Drainer& operator=(const Drainer&) = delete;

        ~Drainer()
        {
            if (m_mailbox == nullptr)
            {
                // Replaced by the one returned from On()
                return;
            }
            auto& impl = *m_mailbox->m_impl;

            for (const auto& raw : impl.RetrieveAll())
            {
                std::apply([&raw](auto&... handlers) { (HandleIfMatching(handlers, raw), ...); },
                           m_handlers);
            }
            impl.Recycle();
        }

        /**
         * @brief Handle messages of type T.
         *
         * Must be chained, i.e., Collect().On<A>(...).On<B>(...), with one handler per type.
         *
         * @param handler taking const T&, os::shared_ptr<const T> or nothing. A generic (auto)
         * handler gets the shared_ptr, which is allocated for small trivially copyable
         * messages: prefer const T& for these.
         */
        template <typename T>
        auto On(auto handler) &&
        {
            using NewHandler = MessageHandler<T, decltype(handler)>;

            static_assert(((Handlers::kIndex != NewHandler::kIndex) && ...),
                          "The message already has a handler");

            auto& mailbox = *std::exchange(m_mailbox, nullptr);

            return Drainer<Handlers..., NewHandler>(
                mailbox,
                std::tuple_cat(std::move(m_handlers),
                               std::tuple<NewHandler>(NewHandler(std::move(handler)))));
        }

    private:
        static void HandleIfMatching(auto& handler, const detail::RawEnvelope& raw)
        {
            if (raw.Index() == handler.kIndex)
            {
                handler(raw);
            }
        }

        // Null after On()
        Mailbox* m_mailbox;
        std::tuple<Handlers...> m_handlers;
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

    // Handles all queued messages, in order, at the end of the statement with the chained On()
    // calls. Messages without a handler are dropped. Messages sent while the handlers run are
    // left for the next Collect() (the notifier is triggered for them).
    //
    // Not reentrant: a handler must not Collect() from its own mailbox.
    Drainer<> Collect()
    {
        return Drainer<>(*this);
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
     * Small trivially copyable messages are sent by value, others are allocated once. Not
     * callable from an ISR (locks, and might allocate).
     */
    template <typename MessageType>
    void Send(MessageType message)
    {
        constexpr auto index = IndexOf<MessageType>();

        const auto envelope = detail::RawEnvelope::Create(index, std::move(message));
        etl::vector<os::shared_ptr<detail::MailboxImpl>, kMaxSubscribersPerMessage> receivers;

        // Lock context
        {
            std::lock_guard lock(m_mutex);

            // Push with the lock held, so that all mailboxes see the same order
            for (const auto& mailbox : m_subscribers[index])
            {
                mailbox->Push(envelope);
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
