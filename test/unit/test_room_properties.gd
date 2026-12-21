extends GutTest
## Tests LiveKitRoom property defaults, enum stability, and safe operations
## on unconnected rooms.


func test_connection_state_initially_disconnected():
	var room := LiveKitRoom.new()
	assert_eq(room.get_connection_state(), LiveKitRoom.STATE_DISCONNECTED,
		"New room should be in STATE_DISCONNECTED")


func test_sid_empty_before_connection():
	var room := LiveKitRoom.new()
	assert_eq(room.get_sid(), "",
		"SID should be empty before connection")


func test_name_empty_before_connection():
	var room := LiveKitRoom.new()
	assert_eq(room.get_name(), "",
		"Room name should be empty before connection")


func test_metadata_empty_before_connection():
	var room := LiveKitRoom.new()
	assert_eq(room.get_metadata(), "",
		"Metadata should be empty before connection")


func test_connection_state_enum_values():
	assert_eq(LiveKitRoom.STATE_DISCONNECTED, 0,
		"STATE_DISCONNECTED should be 0")
	assert_eq(LiveKitRoom.STATE_CONNECTED, 1,
		"STATE_CONNECTED should be 1")
	assert_eq(LiveKitRoom.STATE_RECONNECTING, 2,
		"STATE_RECONNECTING should be 2")


func test_poll_events_on_unconnected_room():
	var room := LiveKitRoom.new()
	# Should not crash or error
	room.poll_events()
	assert_true(true, "poll_events on unconnected room should not crash")


func test_connect_returns_true():
	var room := LiveKitRoom.new()
	var result = room.connect_to_room("ws://127.0.0.1:1", "t", {})
	assert_true(result, "connect_to_room should return true (async connect started)")
	room.disconnect_from_room()
	# Let background threads finish so the destructor doesn't block the
	# main thread during GUT's paint cycle (causes segfault).
	await wait_seconds(0.5)


func test_connect_with_empty_options():
	var room := LiveKitRoom.new()
	var result = room.connect_to_room("ws://127.0.0.1:1", "t", {})
	assert_true(result, "connect with empty options should return true")
	room.disconnect_from_room()
	await wait_seconds(0.5)


func test_connect_with_auto_subscribe_option():
	var room := LiveKitRoom.new()
	var result = room.connect_to_room("ws://127.0.0.1:1", "t", {"auto_subscribe": false})
	assert_true(result, "connect with auto_subscribe option should be accepted")
	room.disconnect_from_room()
	await wait_seconds(0.5)


func test_connect_with_auto_reconnect_false():
	var room := LiveKitRoom.new()
	var result = room.connect_to_room("ws://127.0.0.1:1", "t", {"auto_reconnect": false})
	assert_true(result, "connect with auto_reconnect false should be accepted")
	room.disconnect_from_room()
	await wait_seconds(0.5)


func test_auto_poll_default_true():
	var room := LiveKitRoom.new()
	assert_true(room.get_auto_poll(),
		"auto_poll should default to true")


func test_auto_poll_set_false():
	var room := LiveKitRoom.new()
	room.set_auto_poll(false)
	assert_false(room.get_auto_poll(),
		"auto_poll should be false after set_auto_poll(false)")


func test_auto_poll_set_true_again():
	var room := LiveKitRoom.new()
	room.set_auto_poll(false)
	room.set_auto_poll(true)
	assert_true(room.get_auto_poll(),
		"auto_poll should be true after re-enabling")


func test_room_is_ref_counted():
	var room := LiveKitRoom.new()
	assert_true(room is RefCounted, "LiveKitRoom should be RefCounted")


# Issue #23: a timeout handler that starts another attempt must not have it
# disconnected by the old timeout handler. A listening local socket does not
# reply to the WebSocket handshake, so no remote server is needed.
func test_connection_timeout_handler_can_start_another_attempt():
	if OS.has_feature("web"):
		pending("TCPServer is not available in a web export")
		return
	var endpoint := TCPServer.new()
	var result := endpoint.listen(0, "127.0.0.1")
	assert_eq(result, OK, "silent localhost listener is available")
	if result != OK:
		return
	var url := "ws://127.0.0.1:%d" % endpoint.get_local_port()
	# A syntactically valid but deliberately unsigned dummy token: nothing
	# authenticates at the silent endpoint.
	var token := "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJkZXZrZXkiLCJzdWIiOiJ0ZXN0In0.c2ln"
	var room := LiveKitRoom.new()
	var failures := []
	var on_failure := func(error):
		failures.append(error)
		if failures.size() == 1:
			room.connect_to_room(url, token, {"connect_timeout": 0.3})
	room.connection_failed.connect(on_failure)
	room.connect_to_room(url, token, {"connect_timeout": 0.1})
	var deadline := Time.get_ticks_msec() + 3000
	while failures.size() < 2 and Time.get_ticks_msec() < deadline:
		room.poll_events()
		await wait_process_frames(1)
	endpoint.stop()
	room.connection_failed.disconnect(on_failure)
	assert_eq(failures.size(), 2, "both connection attempts should finish")
	if failures.size() == 2:
		assert_true(str(failures[0]).begins_with("connection timed out"), "the first attempt timed out")
		assert_true(str(failures[1]).begins_with("connection timed out"), "the replacement attempt timed out independently")
	room.disconnect_from_room()
