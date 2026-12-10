extends Node
## LAN co-op transport (autoload "Net"): ENet host/join, UDP broadcast discovery, the roster
## (names + roles) and the RPCs the game uses. Game logic lives in game.gd; every RPC here just
## forwards to it. The host is authoritative: it runs the story scripts, the killer and the world
## state; clients move their own detective and show what the host sends them.

const PORT := 47820
const DISC_PORT := 47821
const MAX_PLAYERS := 3
const PROTO := 1
const ROLE_NAMES := ["ELIAS", "KOVAC", "OFFICER"]

signal roster_changed
signal connected_ok
signal connect_failed
signal session_ended(reason: String)

var active := false
var is_host := false
var my_id := 1
var my_name := "PLAYER"
var roster := {}        # pid -> {"name": String, "role": int}
var found := {}         # ip -> {"name", "n", "seen", "busy"}
var in_game := false    # host: a chapter is running (advertised to joiners)
var game: Node = null

var _bcast: PacketPeerUDP = null
var _listen: PacketPeerUDP = null
var _bcast_t := 0.0

func _ready() -> void:
	multiplayer.peer_connected.connect(_on_peer_connected)
	multiplayer.peer_disconnected.connect(_on_peer_disconnected)
	multiplayer.connected_to_server.connect(_on_connected)
	multiplayer.connection_failed.connect(func() -> void: leave(); connect_failed.emit())
	multiplayer.server_disconnected.connect(func() -> void: leave(); session_ended.emit("THE HOST LEFT THE GAME"))

func is_client() -> bool: return active and not is_host
func role_of(pid: int) -> int: return int(roster[pid].role) if roster.has(pid) else 0
func name_of(pid: int) -> String: return str(roster[pid].name) if roster.has(pid) else "?"
func pids() -> Array:
	var a: Array = roster.keys(); a.sort(); return a

# ---------------- session ----------------
func host(player_name: String) -> int:
	leave()
	var peer := ENetMultiplayerPeer.new()
	var err := peer.create_server(PORT, MAX_PLAYERS - 1)
	if err != OK: return err
	multiplayer.multiplayer_peer = peer
	active = true; is_host = true; my_id = 1; my_name = player_name; in_game = false
	roster = {1: {"name": player_name, "role": 0}}
	_bcast = PacketPeerUDP.new(); _bcast.set_broadcast_enabled(true)
	roster_changed.emit()
	return OK

func join(ip: String, player_name: String) -> int:
	leave()
	var peer := ENetMultiplayerPeer.new()
	var err := peer.create_client(ip, PORT)
	if err != OK: return err
	multiplayer.multiplayer_peer = peer
	active = true; is_host = false; my_name = player_name; my_id = 0
	return OK

func leave() -> void:
	if multiplayer.multiplayer_peer and not (multiplayer.multiplayer_peer is OfflineMultiplayerPeer):
		multiplayer.multiplayer_peer.close()
	multiplayer.multiplayer_peer = OfflineMultiplayerPeer.new()
	active = false; is_host = false; my_id = 1; roster = {}; in_game = false
	if _bcast: _bcast.close(); _bcast = null

func listen() -> void:
	stop_listen(); found = {}
	_listen = PacketPeerUDP.new()
	if _listen.bind(DISC_PORT) != OK: _listen = null
func stop_listen() -> void:
	if _listen: _listen.close(); _listen = null

## Private IPv4 addresses of this device, for showing on the host screen.
func local_ips() -> Array:
	var out: Array = []
	for a in IP.get_local_addresses():
		if a.begins_with("192.168.") or a.begins_with("10.") or (a.begins_with("172.") and int(a.split(".")[1]) >= 16 and int(a.split(".")[1]) <= 31):
			out.append(a)
	return out

func _process(dt: float) -> void:
	if is_host and _bcast:
		_bcast_t -= dt
		if _bcast_t <= 0:
			_bcast_t = 1.0
			var msg := ("DEADAIR|%d|%s|%d|%d" % [PROTO, my_name.replace("|", " "), roster.size(), 1 if in_game else 0]).to_utf8_buffer()
			var dests := ["255.255.255.255"]
			for a in local_ips():
				var p: PackedStringArray = a.split("."); dests.append("%s.%s.%s.255" % [p[0], p[1], p[2]])
			for d in dests:
				_bcast.set_dest_address(d, DISC_PORT); _bcast.put_packet(msg)
	if _listen:
		while _listen.get_available_packet_count() > 0:
			var pkt := _listen.get_packet().get_string_from_utf8(); var ip := _listen.get_packet_ip()
			var f := pkt.split("|")
			if f.size() >= 5 and f[0] == "DEADAIR" and int(f[1]) == PROTO:
				found[ip] = {"name": f[2], "n": int(f[3]), "busy": f[4] == "1", "seen": Time.get_ticks_msec()}
		var now := Time.get_ticks_msec()
		for ip in found.keys():
			if now - int(found[ip].seen) > 3500: found.erase(ip)

# ---------------- roster ----------------
func _on_connected() -> void:
	my_id = multiplayer.get_unique_id()
	c_hello.rpc_id(1, my_name, PROTO)

func _on_peer_connected(_id: int) -> void: pass

func _on_peer_disconnected(id: int) -> void:
	if not is_host: return
	roster.erase(id)
	h_roster.rpc(roster); roster_changed.emit()
	if game: game.net_peer_left(id)

@rpc("any_peer", "reliable")
func c_hello(player_name: String, proto: int) -> void:
	if not is_host: return
	var id := multiplayer.get_remote_sender_id()
	if proto != PROTO or roster.size() >= MAX_PLAYERS:
		h_refuse.rpc_id(id, "VERSION MISMATCH" if proto != PROTO else "GAME IS FULL"); return
	var used := {}
	for p in roster: used[int(roster[p].role)] = true
	var role := 0
	while used.has(role): role += 1
	var nm := player_name.strip_edges().substr(0, 12)
	if nm == "": nm = ROLE_NAMES[role]
	roster[id] = {"name": nm, "role": role}
	h_roster.rpc(roster); roster_changed.emit()
	if game: game.net_peer_joined(id)

@rpc("authority", "reliable")
func h_roster(r: Dictionary) -> void:
	var first := roster.is_empty()
	roster = {}
	for k in r: roster[int(k)] = r[k]
	roster_changed.emit()
	if first and roster.has(my_id): connected_ok.emit()

@rpc("authority", "reliable")
func h_refuse(reason: String) -> void:
	leave(); session_ended.emit(reason)

# ---------------- game messages ----------------
## host -> one client: open an overlay / run a request (req > 0 wants a reply) or apply an effect (req == 0)
func cmd(pid: int, req: int, kind: String, data: Variant, watch := false) -> void:
	if pid == my_id: return
	h_cmd.rpc_id(pid, req, kind, data, watch)
func fx(pids_: Array, kind: String, data: Variant = null) -> void:
	for p in pids_:
		if p != my_id and roster.has(p): h_cmd.rpc_id(p, 0, kind, data, false)
func close(pid: int, req: int) -> void:
	if pid != my_id and roster.has(pid): h_close.rpc_id(pid, req)
func reply(req: int, v: Variant) -> void: c_reply.rpc_id(1, req, v)
func act(kind: String, data: Variant = null) -> void: c_act.rpc_id(1, kind, data)
func send_state(st: Dictionary) -> void: c_state.rpc_id(1, st)
func send_players(d: Dictionary) -> void: h_players.rpc(d)
func send_world(d: Dictionary) -> void: h_world.rpc(d)
func send_world_to(pid: int, d: Dictionary) -> void: h_world.rpc_id(pid, d)

@rpc("authority", "reliable")
func h_cmd(req: int, kind: String, data: Variant, watch: bool) -> void:
	if game: game.net_cmd(req, kind, data, watch)
@rpc("authority", "reliable")
func h_close(req: int) -> void:
	if game: game.net_close(req)
@rpc("any_peer", "reliable")
func c_reply(req: int, v: Variant) -> void:
	if is_host and game: game.net_reply(multiplayer.get_remote_sender_id(), req, v)
@rpc("any_peer", "reliable")
func c_act(kind: String, data: Variant) -> void:
	if is_host and game: game.net_act(multiplayer.get_remote_sender_id(), kind, data)
@rpc("any_peer", "unreliable_ordered")
func c_state(st: Dictionary) -> void:
	if is_host and game: game.net_state(multiplayer.get_remote_sender_id(), st)
@rpc("authority", "unreliable_ordered")
func h_players(d: Dictionary) -> void:
	if game: game.net_players(d)
@rpc("authority", "reliable")
func h_world(d: Dictionary) -> void:
	if game: game.net_world(d)
