#ifndef GODOT_LIVEKIT_PARTICIPANT_H
#define GODOT_LIVEKIT_PARTICIPANT_H

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

namespace godot {

class LiveKitTrack;
class LiveKitLocalTrackPublication;

// Web implementation of LiveKitParticipant, bound to one livekit-client participant. (Not just an
// identity, since a participant who rejoins, or the next connection's local participant, is a
// different participant.)
class LiveKitParticipant : public RefCounted {
    GDCLASS(LiveKitParticipant, RefCounted)

public:
    enum ParticipantKind {
        KIND_STANDARD = 0,
        KIND_INGRESS = 1,
        KIND_EGRESS = 2,
        KIND_SIP = 3,
        KIND_AGENT = 4,
    };

protected:
    static void _bind_methods();

    int room_js_id_ = 0;
    int js_id_ = 0;
    bool local_ = false;
    // The last known state, used once the participant has left the room.
    mutable Dictionary info_;

    Dictionary _info() const;
    Dictionary _publications() const;

public:
    // Binds to the participant described by p_ref (a bridge.js participantRef) in a room.
    void bind_web_participant(int p_room_js_id, const Dictionary &p_ref);
    // Records a newer snapshot of the participant's state, e.g. from an event.
    void update_info(const Dictionary &p_info);
    int get_room_js_id() const { return room_js_id_; }
    int get_js_id() const { return js_id_; }

    String get_sid() const;
    String get_name() const;
    String get_identity() const;
    String get_metadata() const;
    Dictionary get_attributes() const;
    int get_kind() const;
};

class LiveKitLocalParticipant : public LiveKitParticipant {
    GDCLASS(LiveKitLocalParticipant, LiveKitParticipant)

protected:
    static void _bind_methods();

public:
    void publish_data(const PackedByteArray &data, bool reliable, const PackedStringArray &destination_identities, const String &topic);
    void set_metadata(const String &metadata);
    void set_name(const String &name);
    void set_attributes(const Dictionary &attributes);
    void set_track_subscription_permissions(bool allow_all_participants, const PackedStringArray &allowed_identities);

    Dictionary get_track_publications() const;
    Ref<LiveKitLocalTrackPublication> publish_track(const Ref<LiveKitTrack> &track, const Dictionary &options);
    void unpublish_track(const String &track_sid);

    void perform_rpc(const String &destination, const String &method, const String &payload, double timeout);
    void register_rpc_method(const String &method);
    void unregister_rpc_method(const String &method);
};

class LiveKitRemoteParticipant : public LiveKitParticipant {
    GDCLASS(LiveKitRemoteParticipant, LiveKitParticipant)

protected:
    static void _bind_methods();

public:
    Dictionary get_track_publications() const;
};

}

VARIANT_ENUM_CAST(LiveKitParticipant::ParticipantKind);

#endif // GODOT_LIVEKIT_PARTICIPANT_H
