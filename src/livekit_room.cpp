#include "livekit_room.h"
#include "livekit_track.h"
#include "livekit_track_publication.h"
#include "livekit_poller.h"
#include "thread_pool.h"
#ifdef LIVEKIT_E2EE_SUPPORTED
#include "livekit_e2ee.h"
#endif

#include <godot_cpp/variant/utility_functions.hpp>

#include <exception>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <livekit/participant.h>
#include <livekit/local_participant.h>
#include <livekit/remote_participant.h>
#include <livekit/track.h>
#include <livekit/track_publication.h>
#include <livekit/local_track_publication.h>
#include <livekit/remote_track_publication.h>

using namespace godot;

void LiveKitRoom::_bind_methods() {
    ClassDB::bind_method(D_METHOD("connect_to_room", "url", "token", "options"), &LiveKitRoom::connect_to_room);
    ClassDB::bind_method(D_METHOD("disconnect_from_room"), &LiveKitRoom::disconnect_from_room);
    ClassDB::bind_method(D_METHOD("poll_events"), &LiveKitRoom::poll_events);
    ClassDB::bind_method(D_METHOD("get_local_participant"), &LiveKitRoom::get_local_participant);
    ClassDB::bind_method(D_METHOD("get_remote_participants"), &LiveKitRoom::get_remote_participants);
    ClassDB::bind_method(D_METHOD("get_sid"), &LiveKitRoom::get_sid);
    ClassDB::bind_method(D_METHOD("get_name"), &LiveKitRoom::get_name);
    ClassDB::bind_method(D_METHOD("get_metadata"), &LiveKitRoom::get_metadata);
    ClassDB::bind_method(D_METHOD("get_connection_state"), &LiveKitRoom::get_connection_state);
#ifdef LIVEKIT_E2EE_SUPPORTED
    ClassDB::bind_method(D_METHOD("get_e2ee_manager"), &LiveKitRoom::get_e2ee_manager);
#endif

    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "local_participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitLocalParticipant"), "", "get_local_participant");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "remote_participants"), "", "get_remote_participants");
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "sid"), "", "get_sid");
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "name"), "", "get_name");
    ADD_PROPERTY(PropertyInfo(Variant::STRING, "metadata"), "", "get_metadata");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "connection_state"), "", "get_connection_state");

    ClassDB::bind_method(D_METHOD("set_auto_poll", "enabled"), &LiveKitRoom::set_auto_poll);
    ClassDB::bind_method(D_METHOD("get_auto_poll"), &LiveKitRoom::get_auto_poll);
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "auto_poll"), "set_auto_poll", "get_auto_poll");

    // Connection signals
    ADD_SIGNAL(MethodInfo("connected"));
    ADD_SIGNAL(MethodInfo("disconnected"));
    ADD_SIGNAL(MethodInfo("connection_failed",
            PropertyInfo(Variant::STRING, "error")));
    ADD_SIGNAL(MethodInfo("reconnecting"));
    ADD_SIGNAL(MethodInfo("reconnected"));

    // Participant signals
    ADD_SIGNAL(MethodInfo("participant_connected",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteParticipant")));
    ADD_SIGNAL(MethodInfo("participant_disconnected",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteParticipant")));
    ADD_SIGNAL(MethodInfo("participant_metadata_changed",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitParticipant"),
            PropertyInfo(Variant::STRING, "old_metadata"),
            PropertyInfo(Variant::STRING, "new_metadata")));
    ADD_SIGNAL(MethodInfo("participant_name_changed",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitParticipant"),
            PropertyInfo(Variant::STRING, "old_name"),
            PropertyInfo(Variant::STRING, "new_name")));
    ADD_SIGNAL(MethodInfo("participant_attributes_changed",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitParticipant"),
            PropertyInfo(Variant::DICTIONARY, "changed_attributes")));

    // Room metadata
    ADD_SIGNAL(MethodInfo("room_metadata_changed",
            PropertyInfo(Variant::STRING, "old_metadata"),
            PropertyInfo(Variant::STRING, "new_metadata")));

    // Connection quality
    ADD_SIGNAL(MethodInfo("connection_quality_changed",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitParticipant"),
            PropertyInfo(Variant::INT, "quality")));

    // Track signals
    ADD_SIGNAL(MethodInfo("track_published",
            PropertyInfo(Variant::OBJECT, "publication", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteTrackPublication"),
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteParticipant")));
    ADD_SIGNAL(MethodInfo("track_unpublished",
            PropertyInfo(Variant::OBJECT, "publication", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteTrackPublication"),
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteParticipant")));
    ADD_SIGNAL(MethodInfo("track_subscribed",
            PropertyInfo(Variant::OBJECT, "track", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitTrack"),
            PropertyInfo(Variant::OBJECT, "publication", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteTrackPublication"),
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteParticipant")));
    ADD_SIGNAL(MethodInfo("track_unsubscribed",
            PropertyInfo(Variant::OBJECT, "track", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitTrack"),
            PropertyInfo(Variant::OBJECT, "publication", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteTrackPublication"),
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteParticipant")));
    ADD_SIGNAL(MethodInfo("track_muted",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitParticipant"),
            PropertyInfo(Variant::OBJECT, "publication", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitTrackPublication")));
    ADD_SIGNAL(MethodInfo("track_unmuted",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitParticipant"),
            PropertyInfo(Variant::OBJECT, "publication", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitTrackPublication")));
    ADD_SIGNAL(MethodInfo("local_track_published",
            PropertyInfo(Variant::OBJECT, "publication", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitLocalTrackPublication"),
            PropertyInfo(Variant::OBJECT, "track", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitTrack")));
    ADD_SIGNAL(MethodInfo("local_track_unpublished",
            PropertyInfo(Variant::OBJECT, "publication", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitLocalTrackPublication")));

    // Data
    ADD_SIGNAL(MethodInfo("data_received",
            PropertyInfo(Variant::PACKED_BYTE_ARRAY, "data"),
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitRemoteParticipant"),
            PropertyInfo(Variant::INT, "kind"),
            PropertyInfo(Variant::STRING, "topic")));

#ifdef LIVEKIT_E2EE_SUPPORTED
    // E2EE signals
    ADD_SIGNAL(MethodInfo("e2ee_state_changed",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitParticipant"),
            PropertyInfo(Variant::INT, "state")));
    ADD_SIGNAL(MethodInfo("participant_encryption_status_changed",
            PropertyInfo(Variant::OBJECT, "participant", PROPERTY_HINT_RESOURCE_TYPE, "LiveKitParticipant"),
            PropertyInfo(Variant::BOOL, "is_encrypted")));
#endif

    // Connection state enum
    BIND_ENUM_CONSTANT(STATE_DISCONNECTED);
    BIND_ENUM_CONSTANT(STATE_CONNECTED);
    BIND_ENUM_CONSTANT(STATE_RECONNECTING);
}

LiveKitRoom::LiveKitRoom() {
    room = std::make_unique<livekit::Room>();
    delegate = std::make_unique<GodotRoomDelegate>(this);
    room->setDelegate(delegate.get());
    LiveKitPoller::instance().register_room(this, alive_);
}

LiveKitRoom::~LiveKitRoom() {
    LiveKitPoller::instance().unregister_room(this);

    // Prevent new callbacks and completions, including from detached SDK threads.
    alive_->store(false);
    events_->invalidate(true);

    // Detach delegate early — this may unblock a pending connect() by
    // preventing the SDK from waiting on delegate callbacks.
    if (room) {
        room->setDelegate(nullptr);
    }

    // Join disconnect first (it waits on the old connect thread internally).
    disconnect_thread_.join_or_detach(5000);

    // If the connect thread finished, join it and destroy the Room normally.
    // If it's still running (connect() stuck), move the native Room into a
    // detached cleanup thread so it stays alive until connect() returns —
    // destroying the Room while connect() is in progress is use-after-free.
    if (connect_thread_.joinable() && !connect_thread_.finished()) {
        auto orphan_room = std::move(room);
        auto orphan_delegate = std::move(delegate);
        std::thread ct = connect_thread_.release();
        auto done_flag = std::make_shared<std::atomic<bool>>(false);
        ZombieThreadPool::Entry entry;
        entry.done = done_flag;
        entry.thread = std::thread([r = std::move(orphan_room), d = std::move(orphan_delegate), t = std::move(ct), done_flag]() mutable {
            if (t.joinable()) t.join();
            r.reset();
            d.reset();
            done_flag->store(true);
        });
        ZombieThreadPool::instance().add(std::move(entry));
    } else {
        connect_thread_.join_or_detach(5000);
        room.reset();
        delegate.reset();
    }
}

bool LiveKitRoom::connect_to_room(const String &url, const String &token, const Dictionary &options) {
    auto_reconnect_ = options.get("auto_reconnect", true);
    connect_timeout_sec_ = options.get("connect_timeout", 15.0);

    livekit::RoomOptions room_options;
    room_options.auto_subscribe = options.get("auto_subscribe", true);
    room_options.dynacast = options.get("dynacast", false);
    // The pinned SDK otherwise times each signaling connection attempt out at
    // five seconds, independently of our public connect_timeout option. Let
    // the configured overall deadline cover a cold signaling handshake too.
    if (std::isfinite(connect_timeout_sec_) && connect_timeout_sec_ > 0.0) {
        const double timeout_ms = std::max(1.0, std::min(connect_timeout_sec_ * 1000.0, 2147483647.0));
        room_options.connect_timeout = std::chrono::milliseconds(static_cast<int64_t>(timeout_ms));
    }

#ifdef LIVEKIT_E2EE_SUPPORTED
    // Parse E2EE options
    if (options.has("e2ee")) {
        Variant e2ee_var = options["e2ee"];
        Ref<LiveKitE2eeOptions> e2ee_opts = e2ee_var;
        if (e2ee_opts.is_valid()) {
            room_options.encryption = e2ee_opts->to_native();
        }
    }
#endif

    // --- Clean up previous connection state ---

    // Reject both already queued and late events from any prior connection.
    events_->invalidate();
    connection_state = STATE_DISCONNECTED;

    // Clear participant state from the old connection.
    if (local_participant.is_valid()) {
        local_participant->unbind();
    }
    local_participant.unref();
    {
        std::lock_guard<std::mutex> plock(participants_mutex_);
        remote_participants.clear();
    }
#ifdef LIVEKIT_E2EE_SUPPORTED
    e2ee_manager_.unref();
#endif

    // Null delegate on old room, then move old room + old connect thread
    // into a background cleanup thread (same swap pattern as disconnect).
    auto old_room = std::move(room);
    auto old_delegate = std::move(delegate);
    if (old_room) {
        old_room->setDelegate(nullptr);
    }

    // Previous disconnect thread only touches its captured old_room /
    // old_delegate — never `this`.  Safe to detach if still running.
    if (disconnect_thread_.joinable()) {
        disconnect_thread_.detach();
    }

    // Move the old connect thread out so the cleanup lambda can join it.
    std::thread old_ct = connect_thread_.release();

    // Background the old room destruction (may block waiting for connect()).
    disconnect_thread_.start([old_room = std::move(old_room), old_delegate = std::move(old_delegate), old_ct = std::move(old_ct)]() mutable {
        if (old_ct.joinable()) {
            old_ct.join();
        }
        old_room.reset();
        old_delegate.reset();
    });

    // --- Create a fresh native Room ---
    room = std::make_unique<livekit::Room>();
    delegate = std::make_unique<GodotRoomDelegate>(this);
    room->setDelegate(delegate.get());

    // Suppress the delegate's "connected" signal during async connect;
    // _finalize_connection will emit it after participant init.
    connecting_async_ = true;
    disconnected_emitted_ = false;
    connect_start_ = std::chrono::steady_clock::now();

    std::string url_str(url.utf8().get_data());
    std::string token_str(token.utf8().get_data());

    // Run the blocking connect() on a background thread so the main
    // thread (and Godot's rendering/input loop) stays responsive.
    auto events = events_;
    const uint64_t generation = events->generation;
    livekit::Room *room_ptr = room.get();
    const auto start = connect_start_;
    const auto timeout = connect_timeout_sec_;
    connect_thread_.start([this, events, generation, room_ptr, url_str, token_str, room_options, start, timeout]() {
        bool success = false;
        try {
            success = room_ptr->connect(url_str, token_str, room_options);
        } catch (const std::exception &e) {
            UtilityFunctions::push_error("LiveKitRoom::connect_to_room: connection failed: ", String(e.what()));
        } catch (...) {
            UtilityFunctions::push_error("LiveKitRoom::connect_to_room: connection failed with unknown error");
        }
        // The shared queue rejects completions from a disconnected, replaced
        // or destroyed room without dereferencing a stale Godot object.
        const bool expired = timeout > 0.0 &&
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= timeout;
        events->push(generation, [this, success, expired]() {
            if (expired) {
                _fail_connection_timeout();
            } else {
                _finalize_connection(success);
            }
        });
    });

    return true; // "connection started" — result arrives via signals
}

void LiveKitRoom::_finalize_connection(bool success) {
    // If connecting_async_ is already false, the timeout handler already
    // fired connection_failed — don't emit a duplicate signal.
    bool was_connecting = connecting_async_.exchange(false);

    // The connect thread pushed this lambda before exiting, so it should
    // be done or nearly done — use join_or_detach to avoid blocking.
    connect_thread_.join_or_detach(2000);

    if (!was_connecting) {
        return;
    }

    if (success) {
        // Initialize local participant
        if (auto lp = room->localParticipant().lock()) {
            local_participant.instantiate();
            local_participant->bind_participant(lp, lp->identity());
        } else {
            disconnect_from_room();
            emit_signal("connection_failed", String("connection completed without a local participant"));
            return;
        }

        // Initialize remote participants
        auto remotes = room->remoteParticipants();
        for (auto const &r : remotes) {
            auto remote = r.lock();
            if (!remote) {
                continue;
            }
            Ref<LiveKitRemoteParticipant> p;
            p.instantiate();
            p->bind_participant(r, remote->identity());
            std::lock_guard<std::mutex> plock(participants_mutex_);
            remote_participants[p->get_identity()] = p;
        }

#ifdef LIVEKIT_E2EE_SUPPORTED
        // Initialize E2EE manager if available
        auto mgr = room->e2eeManager();
        if (!mgr.expired()) {
            e2ee_manager_.instantiate();
            e2ee_manager_->bind_manager(mgr);
        }
#endif

        // Only publish STATE_CONNECTED after the local participant and E2EE
        // manager are usable. The SDK's initial state callback can arrive earlier.
        connection_state = STATE_CONNECTED;
        emit_signal("connected");
    } else {
        disconnect_from_room();
        emit_signal("connection_failed", String("connect failed"));
    }
}

void LiveKitRoom::poll_events() {
    // Signal handlers are allowed to release their last reference to the room.
    Ref<LiveKitRoom> keep_alive(this);
    // Drain queued completions before checking the running attempt's deadline.
    // The background thread records whether its result arrived before the deadline;
    // a delayed main-thread frame must not discard an on-time SDK connection.
    std::vector<std::function<void()>> events;
    uint64_t generation;
    {
        std::lock_guard<std::mutex> lock(events_->mutex);
        generation = events_->generation;
        events.swap(events_->pending);
    }
    for (auto &fn : events) {
        // Signal handlers may synchronously disconnect or start a replacement
        // room; ignore the rest of the events from the invalidated generation.
        if (generation != events_->generation) {
            break;
        }
        fn();
    }

    if (connecting_async_.load() && connect_timeout_sec_ > 0.0) {
        const double elapsed_sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - connect_start_).count();
        if (elapsed_sec >= connect_timeout_sec_) {
            _fail_connection_timeout();
        }
    }
}

void LiveKitRoom::_fail_connection_timeout() {
    if (!connecting_async_.load()) {
        return;
    }
    const double timeout = connect_timeout_sec_;
    // Disconnect first, so a connection_failed handler can safely begin
    // another attempt without being disconnected by this handler.
    disconnect_from_room();
    emit_signal("connection_failed",
        String("connection timed out after %s seconds")
            .replace("%s", String::num(timeout, 1)));
}

void LiveKitRoom::disconnect_from_room() {
    connecting_async_ = false;

    // Discard pending events and reject late events from the old connection.
    events_->invalidate();

    // Previous disconnect thread only touches its captured old_room /
    // old_delegate — never `this`.  Safe to detach if still running.
    if (disconnect_thread_.joinable()) {
        disconnect_thread_.detach();
    }

    if (local_participant.is_valid()) {
        local_participant->unbind();
    }
    local_participant.unref();
    {
        std::lock_guard<std::mutex> plock(participants_mutex_);
        remote_participants.clear();
    }
#ifdef LIVEKIT_E2EE_SUPPORTED
    e2ee_manager_.unref();
#endif
    connection_state.store(STATE_DISCONNECTED);

    // Detach delegate before destroying the room so the Room destructor
    // does not fire callbacks into a freed delegate (use-after-free).
    auto old_room = std::move(room);
    auto old_delegate = std::move(delegate);
    if (old_room) {
        old_room->setDelegate(nullptr);
    }

    // Recreate room and delegate immediately so the object is ready for reuse.
    room = std::make_unique<livekit::Room>();
    delegate = std::make_unique<GodotRoomDelegate>(this);
    room->setDelegate(delegate.get());

    // Extract the raw connect thread so the disconnect lambda can wait for
    // connect() to finish before deleting the room.
    std::thread ct = connect_thread_.release();

    // SDK has no explicit disconnect; destroying the Room disconnects.
    // The Room destructor tears down networking, which can block for
    // several seconds.  Run it on a background thread so the main thread
    // (and Godot's rendering/input loop) stays responsive.
    disconnect_thread_.start([old_room = std::move(old_room), old_delegate = std::move(old_delegate), ct = std::move(ct)]() mutable {
        // The connect thread dereferences old_room; wait for it to finish
        // before destroying the room.
        if (ct.joinable()) {
            ct.join();
        }
        old_room.reset();
        old_delegate.reset();
    });
}

Ref<LiveKitLocalParticipant> LiveKitRoom::get_local_participant() const {
    return local_participant;
}

Dictionary LiveKitRoom::get_remote_participants() const {
    std::lock_guard<std::mutex> plock(participants_mutex_);
    return remote_participants.duplicate();
}

String LiveKitRoom::get_sid() const {
    if (connecting_async_.load() || connection_state.load() != STATE_CONNECTED)
        return String();
    if (room) {
        auto info = room->roomInfo();
        if (info.sid.has_value()) {
            return String(info.sid.value().c_str());
        }
    }
    return String();
}

String LiveKitRoom::get_name() const {
    if (connecting_async_.load() || connection_state.load() != STATE_CONNECTED)
        return String();
    if (room) {
        auto info = room->roomInfo();
        return String(info.name.c_str());
    }
    return String();
}

String LiveKitRoom::get_metadata() const {
    if (connecting_async_.load() || connection_state.load() != STATE_CONNECTED)
        return String();
    if (room) {
        auto info = room->roomInfo();
        return String(info.metadata.c_str());
    }
    return String();
}

int LiveKitRoom::get_connection_state() const {
    return connection_state.load();
}

void LiveKitRoom::set_auto_poll(bool enabled) {
    if (auto_poll_ == enabled) {
        return;
    }
    auto_poll_ = enabled;
    if (enabled) {
        LiveKitPoller::instance().register_room(this, alive_);
    } else {
        LiveKitPoller::instance().unregister_room(this);
    }
}

bool LiveKitRoom::get_auto_poll() const {
    return auto_poll_;
}

#ifdef LIVEKIT_E2EE_SUPPORTED
Ref<LiveKitE2eeManager> LiveKitRoom::get_e2ee_manager() const {
    return e2ee_manager_;
}
#endif

Ref<LiveKitParticipant> LiveKitRoom::_find_or_create_participant_by_identity(const std::string &identity) {
    String gd_identity = String(identity.c_str());

    if (local_participant.is_valid() && local_participant->get_identity() == gd_identity) {
        return local_participant;
    }
    std::lock_guard<std::mutex> plock(participants_mutex_);
    if (remote_participants.has(gd_identity)) {
        return remote_participants[gd_identity];
    }
    return Ref<LiveKitParticipant>();
}

// GodotRoomDelegate implementations
//
// All callbacks fire on LiveKit SDK background threads.  We MUST NOT
// call any Godot API (Object::call_deferred, Ref::instantiate, Dictionary
// access, etc.) from these threads — doing so crashes the engine.
//
// Instead, each callback captures lightweight C++ data and pushes a
// generation-scoped lambda.  poll_events() (called from GDScript's
// _process on the main thread) drains the queue and safely creates
// Godot wrappers / emits signals.

void LiveKitRoom::GodotRoomDelegate::onParticipantConnected(livekit::Room &r, const livekit::ParticipantConnectedEvent &e) {
    // The event only carries a raw pointer, which the main thread may see after the room has freed it.
    std::string identity(e.participant->identity());
    std::weak_ptr<livekit::Participant> rp = r.remoteParticipant(identity);
    events->push(generation, [room = room, identity, rp]() {
        Ref<LiveKitRemoteParticipant> p;
        p.instantiate();
        p->bind_participant(rp, identity);
        {
            std::lock_guard<std::mutex> plock(room->participants_mutex_);
            room->remote_participants[String(identity.c_str())] = p;
        }
        room->emit_signal("participant_connected", p);
    });
}

void LiveKitRoom::GodotRoomDelegate::onParticipantDisconnected(livekit::Room &r, const livekit::ParticipantDisconnectedEvent &e) {
    std::string identity(e.participant->identity());
    events->push(generation, [room = room, identity]() {
        String gd_identity = String(identity.c_str());
        Ref<LiveKitRemoteParticipant> p;
        {
            std::lock_guard<std::mutex> plock(room->participants_mutex_);
            p = room->remote_participants.get(gd_identity, Variant());
            if (p.is_valid()) {
                room->remote_participants.erase(gd_identity);
            }
        }
        if (p.is_valid()) {
            room->emit_signal("participant_disconnected", p);
        }
    });
}

void LiveKitRoom::GodotRoomDelegate::onConnectionStateChanged(livekit::Room &r, const livekit::ConnectionStateChangedEvent &e) {
    auto state = e.state;
    events->push(generation, [room = room, state]() {
        // Initial connection state is finalized only by the async completion.
        if (room->connecting_async_.load()) {
            return;
        }
        if (state == livekit::ConnectionState::Connected) {
            if (room->connection_state.exchange(STATE_CONNECTED) != STATE_CONNECTED) {
                room->emit_signal("connected");
            }
        } else if (state == livekit::ConnectionState::Disconnected) {
            room->connection_state = STATE_DISCONNECTED;
            if (!room->disconnected_emitted_.exchange(true)) {
                room->emit_signal("disconnected");
            }
        } else if (state == livekit::ConnectionState::Reconnecting) {
            room->connection_state = STATE_RECONNECTING;
        }
    });
}

void LiveKitRoom::GodotRoomDelegate::onDisconnected(livekit::Room &r, const livekit::DisconnectedEvent &e) {
    // onConnectionStateChanged(Disconnected) may also fire for the same
    // event — use disconnected_emitted_ to prevent a double signal.
    events->push(generation, [room = room]() {
        if (room->connecting_async_.load()) {
            return;
        }
        room->connection_state = STATE_DISCONNECTED;
        if (!room->disconnected_emitted_.exchange(true)) {
            room->emit_signal("disconnected");
        }
    });
}

void LiveKitRoom::GodotRoomDelegate::onReconnecting(livekit::Room &r, const livekit::ReconnectingEvent &e) {
    events->push(generation, [room = room]() {
        if (room->connecting_async_.load()) {
            return;
        }
        if (!room->auto_reconnect_.load()) {
            room->connection_state = STATE_DISCONNECTED;
            room->emit_signal("disconnected");
            return;
        }
        room->connection_state = STATE_RECONNECTING;
        room->emit_signal("reconnecting");
    });
}

void LiveKitRoom::GodotRoomDelegate::onReconnected(livekit::Room &r, const livekit::ReconnectedEvent &e) {
    events->push(generation, [room = room]() {
        if (room->connecting_async_.load()) {
            return;
        }
        if (!room->auto_reconnect_.load()) {
            return;
        }
        room->connection_state = STATE_CONNECTED;
        room->emit_signal("reconnected");
    });
}

void LiveKitRoom::GodotRoomDelegate::onRoomMetadataChanged(livekit::Room &r, const livekit::RoomMetadataChangedEvent &e) {
    std::string old_meta(e.old_metadata);
    std::string new_meta(e.new_metadata);
    events->push(generation, [room = room, old_meta, new_meta]() {
        room->emit_signal("room_metadata_changed",
                String(old_meta.c_str()), String(new_meta.c_str()));
    });
}

void LiveKitRoom::GodotRoomDelegate::onConnectionQualityChanged(livekit::Room &r, const livekit::ConnectionQualityChangedEvent &e) {
    std::string identity(e.participant ? e.participant->identity() : "");
    int quality = (int)e.quality;
    events->push(generation, [room = room, identity, quality]() {
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        if (p.is_valid()) {
            room->emit_signal("connection_quality_changed", p, quality);
        }
    });
}

void LiveKitRoom::GodotRoomDelegate::onParticipantMetadataChanged(livekit::Room &r, const livekit::ParticipantMetadataChangedEvent &e) {
    std::string identity(e.participant ? e.participant->identity() : "");
    std::string old_meta(e.old_metadata);
    std::string new_meta(e.new_metadata);
    events->push(generation, [room = room, identity, old_meta, new_meta]() {
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        if (p.is_valid()) {
            room->emit_signal("participant_metadata_changed", p,
                    String(old_meta.c_str()), String(new_meta.c_str()));
        }
    });
}

void LiveKitRoom::GodotRoomDelegate::onParticipantNameChanged(livekit::Room &r, const livekit::ParticipantNameChangedEvent &e) {
    std::string identity(e.participant ? e.participant->identity() : "");
    std::string old_name(e.old_name);
    std::string new_name(e.new_name);
    events->push(generation, [room = room, identity, old_name, new_name]() {
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        if (p.is_valid()) {
            room->emit_signal("participant_name_changed", p,
                    String(old_name.c_str()), String(new_name.c_str()));
        }
    });
}

void LiveKitRoom::GodotRoomDelegate::onParticipantAttributesChanged(livekit::Room &r, const livekit::ParticipantAttributesChangedEvent &e) {
    std::string identity(e.participant ? e.participant->identity() : "");
    std::vector<std::pair<std::string, std::string>> attrs;
    for (const auto &attr : e.changed_attributes) {
        attrs.emplace_back(attr.key, attr.value);
    }
    events->push(generation, [room = room, identity, attrs]() {
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        if (p.is_valid()) {
            Dictionary changed;
            for (const auto &a : attrs) {
                changed[String(a.first.c_str())] = String(a.second.c_str());
            }
            room->emit_signal("participant_attributes_changed", p, changed);
        }
    });
}

// Track delegate callbacks

void LiveKitRoom::GodotRoomDelegate::onTrackPublished(livekit::Room &r, const livekit::TrackPublishedEvent &e) {
    auto pub_sp = e.publication;
    std::string identity(e.participant ? e.participant->identity() : "");
    events->push(generation, [room = room, pub_sp, identity]() {
        Ref<LiveKitRemoteTrackPublication> pub;
        pub.instantiate();
        pub->bind_publication(pub_sp);
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        room->emit_signal("track_published", pub, p);
    });
}

void LiveKitRoom::GodotRoomDelegate::onTrackUnpublished(livekit::Room &r, const livekit::TrackUnpublishedEvent &e) {
    auto pub_sp = e.publication;
    std::string identity(e.participant ? e.participant->identity() : "");
    events->push(generation, [room = room, pub_sp, identity]() {
        Ref<LiveKitRemoteTrackPublication> pub;
        pub.instantiate();
        pub->bind_publication(pub_sp);
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        room->emit_signal("track_unpublished", pub, p);
    });
}

void LiveKitRoom::GodotRoomDelegate::onTrackSubscribed(livekit::Room &r, const livekit::TrackSubscribedEvent &e) {
    auto track_sp = e.track;
    auto pub_sp = e.publication;
    std::string identity(e.participant ? e.participant->identity() : "");
    events->push(generation, [room = room, track_sp, pub_sp, identity]() {
        Ref<LiveKitTrack> track;
        track.instantiate();
        track->bind_track(track_sp);
        Ref<LiveKitRemoteTrackPublication> pub;
        pub.instantiate();
        pub->bind_publication(pub_sp);
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        room->emit_signal("track_subscribed", track, pub, p);
    });
}

void LiveKitRoom::GodotRoomDelegate::onTrackUnsubscribed(livekit::Room &r, const livekit::TrackUnsubscribedEvent &e) {
    auto track_sp = e.track;
    auto pub_sp = e.publication;
    std::string identity(e.participant ? e.participant->identity() : "");
    events->push(generation, [room = room, track_sp, pub_sp, identity]() {
        Ref<LiveKitTrack> track;
        track.instantiate();
        track->bind_track(track_sp);
        Ref<LiveKitRemoteTrackPublication> pub;
        pub.instantiate();
        pub->bind_publication(pub_sp);
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        room->emit_signal("track_unsubscribed", track, pub, p);
    });
}

void LiveKitRoom::GodotRoomDelegate::onTrackMuted(livekit::Room &r, const livekit::TrackMutedEvent &e) {
    auto pub_sp = e.publication;
    std::string identity(e.participant ? e.participant->identity() : "");
    events->push(generation, [room = room, pub_sp, identity]() {
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        Ref<LiveKitTrackPublication> pub;
        pub.instantiate();
        pub->bind_publication(pub_sp);
        room->emit_signal("track_muted", p, pub);
    });
}

void LiveKitRoom::GodotRoomDelegate::onTrackUnmuted(livekit::Room &r, const livekit::TrackUnmutedEvent &e) {
    auto pub_sp = e.publication;
    std::string identity(e.participant ? e.participant->identity() : "");
    events->push(generation, [room = room, pub_sp, identity]() {
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        Ref<LiveKitTrackPublication> pub;
        pub.instantiate();
        pub->bind_publication(pub_sp);
        room->emit_signal("track_unmuted", p, pub);
    });
}

void LiveKitRoom::GodotRoomDelegate::onLocalTrackPublished(livekit::Room &r, const livekit::LocalTrackPublishedEvent &e) {
    auto pub_sp = e.publication;
    auto track_sp = e.track;
    events->push(generation, [room = room, pub_sp, track_sp]() {
        Ref<LiveKitLocalTrackPublication> pub;
        pub.instantiate();
        pub->bind_publication(pub_sp);
        Ref<LiveKitTrack> track;
        track.instantiate();
        track->bind_track(track_sp);
        room->emit_signal("local_track_published", pub, track);
    });
}

void LiveKitRoom::GodotRoomDelegate::onLocalTrackUnpublished(livekit::Room &r, const livekit::LocalTrackUnpublishedEvent &e) {
    auto pub_sp = e.publication;
    events->push(generation, [room = room, pub_sp]() {
        Ref<LiveKitLocalTrackPublication> pub;
        pub.instantiate();
        pub->bind_publication(pub_sp);
        room->emit_signal("local_track_unpublished", pub);
    });
}

void LiveKitRoom::GodotRoomDelegate::onUserPacketReceived(livekit::Room &r, const livekit::UserDataPacketEvent &e) {
    std::vector<uint8_t> data_copy(e.data.begin(), e.data.end());
    std::string identity(e.participant ? e.participant->identity() : "");
    int kind = (int)e.kind;
    std::string topic(e.topic);
    events->push(generation, [room = room, data_copy, identity, kind, topic]() {
        PackedByteArray data;
        data.resize(data_copy.size());
        memcpy(data.ptrw(), data_copy.data(), data_copy.size());
        Ref<LiveKitParticipant> p;
        if (!identity.empty()) {
            p = room->_find_or_create_participant_by_identity(identity);
        }
        String gd_topic = topic.empty() ? String() : String(topic.c_str());
        room->emit_signal("data_received", data, p, kind, gd_topic);
    });
}

#ifdef LIVEKIT_E2EE_SUPPORTED
void LiveKitRoom::GodotRoomDelegate::onE2eeStateChanged(livekit::Room &r, const livekit::E2eeStateChangedEvent &e) {
    std::string identity(e.participant ? e.participant->identity() : "");
    int state = (int)e.state;
    events->push(generation, [room = room, identity, state]() {
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        if (p.is_valid()) {
            room->emit_signal("e2ee_state_changed", p, state);
        }
    });
}

void LiveKitRoom::GodotRoomDelegate::onParticipantEncryptionStatusChanged(livekit::Room &r, const livekit::ParticipantEncryptionStatusChangedEvent &e) {
    std::string identity(e.participant ? e.participant->identity() : "");
    bool encrypted = e.is_encrypted;
    events->push(generation, [room = room, identity, encrypted]() {
        Ref<LiveKitParticipant> p = room->_find_or_create_participant_by_identity(identity);
        if (p.is_valid()) {
            room->emit_signal("participant_encryption_status_changed", p, encrypted);
        }
    });
}
#endif
