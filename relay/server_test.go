package main

import (
	"bytes"
	"fmt"
	"net"
	"net/netip"
	"strconv"
	"strings"
	"sync"
	"testing"
	"time"
)

var nextTestPort = 39100

func testServer(t *testing.T, change func(*Config)) (*Server, netip.AddrPort) {
	t.Helper()
	cfg := DefaultConfig()
	cfg.Bind = "127.0.0.1"
	cfg.ControlPort = 0
	cfg.PortMin = nextTestPort
	cfg.PortMax = nextTestPort + 9
	nextTestPort += 10
	cfg.Sweep = 20 * time.Millisecond
	cfg.CreatesPerMinute = 1000
	cfg.LookupsPerMinute = 1000
	cfg.RoomsPerIP = 100
	if change != nil {
		change(&cfg)
	}
	s, err := NewServer(cfg)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(s.Close)
	return s, s.ControlAddr()
}

type peer struct {
	t    *testing.T
	conn *net.UDPConn
}

func newPeer(t *testing.T) *peer {
	t.Helper()
	conn, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { conn.Close() })
	return &peer{t, conn}
}

func (p *peer) send(to netip.AddrPort, data []byte) {
	p.t.Helper()
	if _, err := p.conn.WriteToUDPAddrPort(data, to); err != nil {
		p.t.Fatal(err)
	}
}

// ask sends a padded control request, the way the plugin does.
func (p *peer) ask(to netip.AddrPort, msg string, size int) {
	p.t.Helper()
	for len(msg) < size {
		msg += " "
	}
	p.send(to, []byte(msg))
}

func (p *peer) recv(wait time.Duration) ([]byte, netip.AddrPort, bool) {
	buf := make([]byte, 4096)
	p.conn.SetReadDeadline(time.Now().Add(wait))
	n, from, err := p.conn.ReadFromUDPAddrPort(buf)
	if err != nil {
		return nil, netip.AddrPort{}, false
	}
	return buf[:n], from, true
}

func (p *peer) want(wait time.Duration) string {
	p.t.Helper()
	data, _, ok := p.recv(wait)
	if !ok {
		p.t.Fatal("expected a packet, got nothing")
	}
	return string(data)
}

func (p *peer) wantNothing() {
	p.t.Helper()
	if data, _, ok := p.recv(120 * time.Millisecond); ok {
		p.t.Fatalf("expected nothing, got %q", data)
	}
}

type hosted struct {
	code, token string
	room        netip.AddrPort
}

// host makes a room and checks in on its port, like the host's plugin.
func host(t *testing.T, p *peer, control netip.AddrPort, public bool, players int) hosted {
	t.Helper()
	pub := "0"
	if public {
		pub = "1"
	}
	p.ask(control, fmt.Sprintf("WM2R|HOST|1|%s|%d|298|Andrew|Neon Heights Rings", pub, players), 512)
	f := strings.Split(p.want(time.Second), "|")
	if len(f) != 5 || f[1] != "ROOM" {
		t.Fatalf("bad HOST reply: %v", f)
	}
	port, _ := strconv.Atoi(f[3])
	h := hosted{code: f[2], token: f[4], room: netip.AddrPortFrom(control.Addr(), uint16(port))}
	if len(h.code) != 5 {
		t.Fatalf("room code should be 5 digits, got %q", h.code)
	}
	p.send(h.room, []byte("WM2R|BIND|"+h.token))
	if got := p.want(time.Second); got != "WM2R|OK|1" {
		t.Fatalf("bad BIND reply: %q", got)
	}
	return h
}

func join(t *testing.T, p *peer, control netip.AddrPort, code string) []string {
	t.Helper()
	p.ask(control, "WM2R|JOIN|1|"+code, 512)
	return strings.Split(p.want(time.Second), "|")
}

func frame(id uint16, payload string) []byte {
	return append([]byte{dataByte, byte(id >> 8), byte(id)}, payload...)
}

func TestTwoPlayersThroughARoom(t *testing.T) {
	_, control := testServer(t, nil)
	hostPC, friend1, friend2 := newPeer(t), newPeer(t), newPeer(t)
	h := host(t, hostPC, control, false, 4)

	// Nobody gets into the room by guessing its port. They have to look the code up first.
	friend1.send(h.room, []byte("sneaking in"))
	hostPC.wantNothing()

	if f := join(t, friend1, control, "00000"); f[1] != "NONE" {
		t.Fatalf("a wrong code should find nothing, got %v", f)
	}
	f := join(t, friend1, control, h.code)
	if len(f) != 9 || f[1] != "GO" || f[2] != strconv.Itoa(int(h.room.Port())) || f[3] != "298" || f[4] != "1" || f[5] != "4" || f[6] != "Andrew" || f[7] != "Neon Heights Rings" || f[8] != "" {
		t.Fatalf("bad JOIN reply: %v", f)
	}

	// Friend -> host arrives tagged with a player number.
	friend1.send(h.room, []byte("hello from 1"))
	got := hostPC.want(time.Second)
	if got[0] != dataByte || got[3:] != "hello from 1" {
		t.Fatalf("host got %q", got)
	}
	id1 := uint16(got[1])<<8 | uint16(got[2])

	// One lookup lets one player in. Someone else at the same address needs a lookup of their own.
	friend2.send(h.room, []byte("riding along"))
	hostPC.wantNothing()
	if f := join(t, friend2, control, h.code); f[1] != "GO" || f[4] != "2" {
		t.Fatalf("second friend's lookup failed: %v", f)
	}
	friend2.send(h.room, []byte("hello from 2"))
	got = hostPC.want(time.Second)
	id2 := uint16(got[1])<<8 | uint16(got[2])
	if id1 == id2 || got[3:] != "hello from 2" {
		t.Fatalf("second player should get a number of their own: %d %d %q", id1, id2, got)
	}

	// Host -> a player arrives as the plain game packet, and comes from the room's address.
	hostPC.send(h.room, frame(id2, "for player 2"))
	hostPC.send(h.room, frame(id1, "for player 1"))
	data, from, ok := friend1.recv(time.Second)
	if !ok || string(data) != "for player 1" || from != h.room {
		t.Fatalf("friend1 got %q from %v", data, from)
	}
	if got := friend2.want(time.Second); got != "for player 2" {
		t.Fatalf("friend2 got %q", got)
	}
	friend1.wantNothing()

	// A packet for a player who isn't there goes nowhere.
	hostPC.send(h.room, frame(999, "nobody"))
	friend1.wantNothing()
	friend2.wantNothing()

	// The host's check-in reports how many are in the room.
	hostPC.send(h.room, []byte("WM2R|BIND|"+h.token))
	if got := hostPC.want(time.Second); got != "WM2R|OK|3" {
		t.Fatalf("expected 3 players, got %q", got)
	}
}

func TestPublicListAndPrivateRooms(t *testing.T) {
	_, control := testServer(t, nil)
	a, b, viewer := newPeer(t), newPeer(t), newPeer(t)
	pub := host(t, a, control, true, 6)
	priv := host(t, b, control, false, 6)

	viewer.ask(control, "WM2R|LIST|1", 1200)
	reply := viewer.want(time.Second)
	lines := strings.Split(reply, "\n")
	if lines[0] != "WM2R|ROOMS|1" || len(lines) != 2 {
		t.Fatalf("expected one public room, got %q", reply)
	}
	if lines[1] != pub.code+"|298|1|6|Andrew|Neon Heights Rings" {
		t.Fatalf("bad room line %q", lines[1])
	}
	if strings.Contains(reply, priv.code) {
		t.Fatal("private room showed up in the public list")
	}
}

func TestRepliesAreNeverBiggerThanRequests(t *testing.T) {
	_, control := testServer(t, nil)
	p := newPeer(t)
	for i := 0; i < 5; i++ {
		host(t, newPeer(t), control, true, 6)
	}

	// Too short to count as a request at all.
	p.send(control, []byte("WM2R|PING|1"))
	p.wantNothing()
	p.send(control, []byte("WM2R|LIST|1"))
	p.wantNothing()

	for _, size := range []int{48, 100, 300, 1200} {
		p.ask(control, "WM2R|LIST|1", size)
		reply := p.want(time.Second)
		if len(reply) > size {
			t.Fatalf("asked with %d bytes, got %d back", size, len(reply))
		}
		for _, line := range strings.Split(reply, "\n")[1:] {
			if len(strings.Split(line, "|")) != 6 {
				t.Fatalf("list was cut in the middle of a line: %q", line)
			}
		}
	}
	p.ask(control, "WM2R|PING|abc", 48)
	if got := p.want(time.Second); !strings.HasPrefix(got, "WM2R|PONG|abc|5|") {
		t.Fatalf("bad PONG %q", got)
	}
}

func TestRoomClosesWhenTheHostLeaves(t *testing.T) {
	s, control := testServer(t, func(c *Config) {
		c.BindTimeout = 150 * time.Millisecond
		c.HostTimeout = 150 * time.Millisecond
		c.PortMax = c.PortMin // room for exactly one room
	})
	hostPC, friend := newPeer(t), newPeer(t)

	// A room nobody checks in on goes away, and its port can be used again.
	hostPC.ask(control, "WM2R|HOST|1|0|4|298|Andrew|Map", 512)
	first := strings.Split(hostPC.want(time.Second), "|")
	hostPC.ask(control, "WM2R|HOST|1|0|4|298|Andrew|Map", 512)
	if got := hostPC.want(time.Second); got != "WM2R|FULL" {
		t.Fatalf("expected FULL with every port taken, got %q", got)
	}
	if f := join(t, friend, control, first[2]); f[1] != "NONE" {
		t.Fatalf("a room without its host shouldn't be joinable, got %v", f)
	}
	time.Sleep(300 * time.Millisecond)
	if rooms, _, _ := s.Stats(); rooms != 0 {
		t.Fatalf("room should have expired, %d left", rooms)
	}

	// A room whose host stops checking in goes away too.
	h := host(t, hostPC, control, false, 4)
	if f := join(t, friend, control, h.code); f[1] != "GO" {
		t.Fatalf("join failed: %v", f)
	}
	time.Sleep(300 * time.Millisecond)
	if f := join(t, friend, control, h.code); f[1] != "NONE" {
		t.Fatalf("room should be gone, got %v", f)
	}

	// And the host can close it on purpose.
	h = host(t, hostPC, control, false, 4)
	hostPC.send(h.room, []byte("WM2R|CLOSE|wrong-token"))
	if f := join(t, friend, control, h.code); f[1] != "GO" {
		t.Fatalf("a wrong token shouldn't close the room: %v", f)
	}
	hostPC.send(h.room, []byte("WM2R|CLOSE|"+h.token))
	time.Sleep(50 * time.Millisecond)
	if f := join(t, friend, control, h.code); f[1] != "NONE" {
		t.Fatalf("room should be closed, got %v", f)
	}
}

func TestLimits(t *testing.T) {
	_, control := testServer(t, func(c *Config) {
		c.RoomsPerIP = 2
		c.LookupsPerMinute = 5
		c.ClientRate = 1000
	})
	hostPC := newPeer(t)
	h := host(t, hostPC, control, false, 3) // host plus two friends
	host(t, newPeer(t), control, false, 3)
	hostPC.ask(control, "WM2R|HOST|1|0|4|298|Andrew|Map", 512)
	if got := hostPC.want(time.Second); got != "WM2R|SLOW" {
		t.Fatalf("third room from one address should be refused, got %q", got)
	}

	// Room is full after two friends.
	f1, f2, f3 := newPeer(t), newPeer(t), newPeer(t)
	join(t, f1, control, h.code)
	f1.send(h.room, []byte("a"))
	hostPC.want(time.Second)
	join(t, f2, control, h.code)
	f2.send(h.room, []byte("b"))
	hostPC.want(time.Second)
	f3.send(h.room, []byte("c"))
	hostPC.wantNothing()
	if f := join(t, f3, control, h.code); f[1] != "BUSY" {
		t.Fatalf("expected BUSY, got %v", f)
	}

	// One player can't flood the host: at 1000 bytes a second, 100 packets of 100 bytes mostly get dropped.
	for i := 0; i < 100; i++ {
		f1.send(h.room, bytes.Repeat([]byte{'x'}, 100))
	}
	through := 0
	for {
		if _, _, ok := hostPC.recv(100 * time.Millisecond); !ok {
			break
		}
		through++
	}
	if through == 0 || through > 30 {
		t.Fatalf("expected roughly 20 of 100 packets through, got %d", through)
	}

	// Guessing codes gets cut off.
	slow := false
	for i := 0; i < 10; i++ {
		if f := join(t, f3, control, "12345"); f[1] == "SLOW" {
			slow = true
		}
	}
	if !slow {
		t.Fatal("code guessing was never slowed down")
	}
}

func TestHostCanMoveAndOldVersionsAreTold(t *testing.T) {
	_, control := testServer(t, nil)
	hostPC, friend := newPeer(t), newPeer(t)
	h := host(t, hostPC, control, false, 4)
	join(t, friend, control, h.code)

	// The host's router gave it a new port: the next check-in moves the room's traffic there.
	moved := newPeer(t)
	moved.send(h.room, []byte("WM2R|BIND|not-the-token"))
	moved.wantNothing()
	moved.send(h.room, []byte("WM2R|BIND|"+h.token))
	moved.want(time.Second)
	friend.send(h.room, []byte("still here"))
	if got := moved.want(time.Second); got[3:] != "still here" {
		t.Fatalf("host got %q at its new address", got)
	}
	hostPC.wantNothing()

	friend.ask(control, "WM2R|JOIN|0|"+h.code, 512)
	if got := friend.want(time.Second); got != "WM2R|OLD" {
		t.Fatalf("an old plugin should be told to update, got %q", got)
	}
}

// hostProxy is what the host's plugin does, written out in Go: every remote player gets a local socket of
// their own that talks to the game on the same PC, so the game sees each player as a separate connection.
func hostProxy(t *testing.T, tunnel *net.UDPConn, room, game netip.AddrPort, stop chan struct{}) {
	var mu sync.Mutex
	players := map[uint16]*net.UDPConn{}
	go func() {
		<-stop
		mu.Lock()
		for _, c := range players {
			c.Close()
		}
		mu.Unlock()
	}()
	buf := make([]byte, 4096)
	for {
		n, from, err := tunnel.ReadFromUDPAddrPort(buf)
		if err != nil {
			return
		}
		if from != room || n < 3 || buf[0] != dataByte {
			continue
		}
		id := uint16(buf[1])<<8 | uint16(buf[2])
		mu.Lock()
		local := players[id]
		if local == nil {
			local, err = net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
			if err != nil {
				mu.Unlock()
				t.Error(err)
				return
			}
			players[id] = local
			go func(id uint16, local *net.UDPConn) {
				back := make([]byte, 4096)
				back[0], back[1], back[2] = dataByte, byte(id>>8), byte(id)
				for {
					n, from, err := local.ReadFromUDPAddrPort(back[3:])
					if err != nil {
						return
					}
					if from == game {
						tunnel.WriteToUDPAddrPort(back[:3+n], room)
					}
				}
			}(id, local)
		}
		mu.Unlock()
		local.WriteToUDPAddrPort(buf[3:n], game)
	}
}

// The whole path: friend's game -> relay -> host's plugin -> host's game, and back.
func TestEndToEndWithAGameServer(t *testing.T) {
	_, control := testServer(t, nil)

	// Stand-in for Rocket League hosting on the host's PC: answers every packet, and tells players apart
	// by the address they come from, like the real game does.
	gameConn, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	defer gameConn.Close()
	game := gameConn.LocalAddr().(*net.UDPAddr).AddrPort()
	go func() {
		seen := map[netip.AddrPort]int{}
		buf := make([]byte, 4096)
		for {
			n, from, err := gameConn.ReadFromUDPAddrPort(buf)
			if err != nil {
				return
			}
			if _, ok := seen[from]; !ok {
				seen[from] = len(seen) + 1
			}
			gameConn.WriteToUDPAddrPort([]byte(fmt.Sprintf("player%d:%s", seen[from], buf[:n])), from)
		}
	}()

	hostPC := newPeer(t)
	h := host(t, hostPC, control, false, 8)
	stop := make(chan struct{})
	defer close(stop)
	go hostProxy(t, hostPC.conn, h.room, game, stop)

	friends := []*peer{newPeer(t), newPeer(t), newPeer(t)}
	for i, f := range friends {
		if r := join(t, f, control, h.code); r[1] != "GO" {
			t.Fatalf("join failed: %v", r)
		}
		for round := 0; round < 3; round++ {
			msg := fmt.Sprintf("f%d-r%d", i, round)
			f.send(h.room, []byte(msg))
			if got, want := f.want(time.Second), fmt.Sprintf("player%d:%s", i+1, msg); got != want {
				t.Fatalf("friend %d got %q, want %q", i, got, want)
			}
		}
	}
}

// The current way to get a room: ask, get a pass back, ask again with the pass.
func TestRoomNeedsAPassFromTheSameAddress(t *testing.T) {
	s, control := testServer(t, func(c *Config) { c.PortMax = c.PortMin + 19 })
	hostPC, other := newPeer(t), newPeer(t)
	const ask = "WM2R|HOST|1|0|4|298|Andrew|Neon Heights Rings|"

	hostPC.ask(control, ask, 512)
	first := strings.Split(hostPC.want(time.Second), "|")
	if len(first) != 3 || first[1] != "TRY" || len(first[2]) != 16 {
		t.Fatalf("asking without a pass should hand one out, got %v", first)
	}
	if rooms, _, _ := s.Stats(); rooms != 0 {
		t.Fatal("nothing should be set aside before the pass comes back")
	}

	// A made-up pass, or a real one used from somewhere else, gets no room.
	hostPC.ask(control, ask+"0123456789abcdef", 512)
	if got := hostPC.want(time.Second); !strings.HasPrefix(got, "WM2R|TRY|") {
		t.Fatalf("a made-up pass should be refused, got %q", got)
	}
	other.ask(control, ask+first[2], 512)
	if got := other.want(time.Second); !strings.HasPrefix(got, "WM2R|TRY|") {
		t.Fatalf("a pass from another address should be refused, got %q", got)
	}
	if rooms, _, _ := s.Stats(); rooms != 0 {
		t.Fatal("refused passes shouldn't make rooms")
	}

	// The real pass makes a room, and asking again gives the same room back.
	hostPC.ask(control, ask+first[2]+"|123456789", 512)
	room := hostPC.want(time.Second)
	if !strings.HasPrefix(room, "WM2R|ROOM|") {
		t.Fatalf("expected a room, got %q", room)
	}
	hostPC.ask(control, ask+first[2]+"|123456789", 512)
	if again := hostPC.want(time.Second); again != room {
		t.Fatalf("asking twice should give the same room: %q vs %q", room, again)
	}
	if rooms, _, _ := s.Stats(); rooms != 1 {
		t.Fatalf("expected exactly one room, have %d", rooms)
	}

	// Rooms asked for the old way, with no pass, can only pile up so far while nobody checks in on them.
	full := false
	for i := 0; i < 15; i++ {
		hostPC.ask(control, "WM2R|HOST|1|0|4|298|Andrew|Map", 512)
		if hostPC.want(time.Second) == "WM2R|FULL" {
			full = true
			if i != 10 {
				t.Fatalf("expected the 11th unchecked room to be refused, it was number %d", i+1)
			}
			break
		}
	}
	if !full {
		t.Fatal("unchecked rooms were never capped")
	}
}

func TestPacketsAreCarriedWholeOrNotAtAll(t *testing.T) {
	_, control := testServer(t, func(c *Config) { c.ClientRate = 1 << 20; c.TotalRate = 1 << 24 })
	hostPC, friend := newPeer(t), newPeer(t)
	h := host(t, hostPC, control, false, 4)
	join(t, friend, control, h.code)

	// Player -> host, right at the limit and one over.
	friend.send(h.room, bytes.Repeat([]byte{'a'}, maxPacket))
	got := hostPC.want(time.Second)
	if len(got) != maxPacket+frameBytes {
		t.Fatalf("a %d byte packet reached the host as %d bytes", maxPacket, len(got)-frameBytes)
	}
	id := uint16(got[1])<<8 | uint16(got[2])
	friend.send(h.room, bytes.Repeat([]byte{'a'}, maxPacket+1))
	hostPC.wantNothing()

	// Host -> player, same two sizes. The biggest one used to arrive three bytes short.
	hostPC.send(h.room, frame(id, strings.Repeat("b", maxPacket)))
	if got := friend.want(time.Second); len(got) != maxPacket {
		t.Fatalf("a %d byte packet reached the player as %d bytes", maxPacket, len(got))
	}
	hostPC.send(h.room, frame(id, strings.Repeat("b", maxPacket+1)))
	friend.wantNothing()
}

func TestServerWideAndPacketCaps(t *testing.T) {
	// Lots of tiny packets are capped by count, not just by size.
	_, control := testServer(t, func(c *Config) { c.ClientPackets = 50 })
	hostPC, friend := newPeer(t), newPeer(t)
	h := host(t, hostPC, control, false, 4)
	join(t, friend, control, h.code)
	for i := 0; i < 500; i++ {
		friend.send(h.room, []byte{'x'})
	}
	through := 0
	for {
		if _, _, ok := hostPC.recv(100 * time.Millisecond); !ok {
			break
		}
		through++
	}
	if through == 0 || through > 130 {
		t.Fatalf("expected roughly 100 of 500 tiny packets through, got %d", through)
	}

	// And the server as a whole only carries so much, however many players there are.
	_, control = testServer(t, func(c *Config) { c.TotalRate = 2000; c.ClientRate = 1 << 20 })
	hostPC, friend = newPeer(t), newPeer(t)
	h = host(t, hostPC, control, false, 4)
	join(t, friend, control, h.code)
	for i := 0; i < 100; i++ {
		friend.send(h.room, bytes.Repeat([]byte{'x'}, 400))
	}
	through = 0
	for {
		if _, _, ok := hostPC.recv(100 * time.Millisecond); !ok {
			break
		}
		through++
	}
	if through == 0 || through > 14 {
		t.Fatalf("expected roughly 10 of 100 packets within the server's budget, got %d", through)
	}
}

// The host's map file size rides along, so a friend's plugin can spot a different version before joining.
func TestMapSizeReachesTheJoiner(t *testing.T) {
	_, control := testServer(t, nil)
	hostPC, friend := newPeer(t), newPeer(t)
	const ask = "WM2R|HOST|1|0|4|298|Andrew|Neon Heights Rings|"
	hostPC.ask(control, ask+"|52428800", 512)
	pass := strings.Split(hostPC.want(time.Second), "|")[2]
	hostPC.ask(control, ask+pass+"|52428800", 512)
	room := strings.Split(hostPC.want(time.Second), "|")
	port, _ := strconv.Atoi(room[3])
	hostPC.send(netip.AddrPortFrom(control.Addr(), uint16(port)), []byte("WM2R|BIND|"+room[4]))
	hostPC.want(time.Second)
	if f := join(t, friend, control, room[2]); len(f) != 9 || f[8] != "52428800" {
		t.Fatalf("expected the map size in the answer, got %v", f)
	}
}
