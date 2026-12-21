extends "res://test/integration/test_helper.gd"
## Integration tests for room connection lifecycle.


func test_connect_emits_connected():
	if _skip_if_no_server():
		return
	_room.connect_to_room(_livekit_url, _token_1, {})
	var connected = await _poll_until(_room, func():
		return _room.get_connection_state() == LiveKitRoom.STATE_CONNECTED)
	assert_true(connected, "Room should reach STATE_CONNECTED")
	assert_not_null(_room.get_local_participant(),
		"Local participant should not be null after connecting")
	assert_ne(_room.get_sid(), "",
		"Room SID should not be empty after connecting")


func test_invalid_token_emits_connection_failed():
	if _skip_if_no_server():
		return
	# An Array so the lambda can mutate shared state (lambdas capture locals by value).
	var state := [false]  # [failed]
	_room.connection_failed.connect(func(_err: String):
		state[0] = true
	)
	_room.connect_to_room(_livekit_url, "clearly-invalid-token", {})
	var failed = await _poll_until(_room, func(): return state[0], 10.0)
	assert_true(failed, "connection_failed signal should fire with invalid token")
	assert_eq(_room.get_connection_state(), LiveKitRoom.STATE_DISCONNECTED,
		"Room should be STATE_DISCONNECTED after connection_failed")


func test_disconnect_after_connect():
	if _skip_if_no_server():
		return
	_room.connect_to_room(_livekit_url, _token_1, {})
	await _poll_until(_room, func():
		return _room.get_connection_state() == LiveKitRoom.STATE_CONNECTED)
	_room.disconnect_from_room()
	var disconnected = await _poll_until(_room, func():
		return _room.get_connection_state() == LiveKitRoom.STATE_DISCONNECTED)
	assert_true(disconnected,
		"Room should return to STATE_DISCONNECTED after disconnect")
	assert_null(_room.get_local_participant(),
		"Local participant should be null after disconnect")


func test_reconnect_after_disconnect():
	if _skip_if_no_server():
		return
	_room.connect_to_room(_livekit_url, _token_1, {})
	await _poll_until(_room, func():
		return _room.get_connection_state() == LiveKitRoom.STATE_CONNECTED)
	_room.disconnect_from_room()
	await _poll_until(_room, func():
		return _room.get_connection_state() == LiveKitRoom.STATE_DISCONNECTED)
	# Second connect should succeed
	_room.connect_to_room(_livekit_url, _token_1, {})
	var reconnected = await _poll_until(_room, func():
		return _room.get_connection_state() == LiveKitRoom.STATE_CONNECTED)
	assert_true(reconnected, "Second connect should succeed")


# Regression: the connection state is only useful once its participant has been bound.
func test_connected_state_and_signal_are_ready():
	if _skip_if_no_server():
		return
	var ready_signals := []
	_room.connected.connect(func():
		ready_signals.append(_room.get_local_participant() != null and not _room.get_sid().is_empty())
	)
	_room.connect_to_room(_livekit_url, _token_1, {})
	assert_true(await _poll_until(_room, func():
		return _room.get_connection_state() == LiveKitRoom.STATE_CONNECTED, 15.0))
	assert_not_null(_room.get_local_participant())
	assert_ne(_room.get_sid(), "")
	await _poll_until(_room, func(): return not ready_signals.is_empty())
	assert_eq(ready_signals, [true], "connected must be emitted once, after room properties are available")


# Regression: a timeout's signal handler can connect to a new room without the
# old SDK attempt's failure/completion invalidating the new one. Use a silent
# localhost socket to guarantee that the first attempt does not answer.
func test_timeout_handler_can_connect_again():
	if _skip_if_no_server():
		return
	if OS.has_feature("web"):
		pending("Local TCPServer is not available in web exports")
		return
	var server := TCPServer.new()
	assert_eq(server.listen(0, "127.0.0.1"), OK, "create a silent local endpoint")
	var silent_url := "ws://127.0.0.1:%d" % server.get_local_port()
	var failures := []
	_room.connection_failed.connect(func(error):
		failures.append(error)
		if failures.size() == 1:
			_room.connect_to_room(_livekit_url, _token_1, {"connect_timeout": 15.0})
	)
	_room.connect_to_room(silent_url, _token_1, {"connect_timeout": 0.2})
	var connected := await _poll_until(_room, func():
		return _room.get_connection_state() == LiveKitRoom.STATE_CONNECTED, 16.0)
	server.stop()
	assert_true(connected, "new connection should survive old attempt's timeout")
	assert_not_null(_room.get_local_participant())
	assert_eq(failures.size(), 1, "late failure from the old attempt must not reach the new one")
