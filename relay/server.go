package main

import (
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/hex"
	"fmt"
	"math/big"
	"net"
	"net/netip"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"time"
	"unicode"
)

const (
	protoVersion = "1"
	magic        = "WM2R|"
	dataByte     = 0xD7 // first byte of a game packet travelling between the relay and the host
	minRequest   = 48   // control requests shorter than this are ignored
	maxPacket    = 2048 // biggest game packet carried. Anything longer is dropped, never cut short
	frameBytes   = 3    // the marker and player number in front of a packet between the relay and the host
	relayBuild   = "2"  // goes out in every PONG, so it's easy to tell which build a server is running
)

// Config is everything that can be tuned. DefaultConfig has the values the real server runs with.
type Config struct {
	Bind        string // address to listen on
	ControlPort int    // 0 picks a free one (tests)
	PortMin     int    // room ports, one per room
	PortMax     int

	MaxClients            int // most players that can join one room, whatever the host asks for
	RoomsPerIP            int // most rooms one address can have open at once
	ClientRate            int // bytes per second each player may send, and receive
	ClientPackets         int // packets per second each player may send, and receive
	TotalRate             int // bytes per second the whole server will carry, all rooms together
	TotalCreatesPerMinute int // rooms the whole server will open in a minute

	BindTimeout   time.Duration // a new room closes if its host never shows up
	HostTimeout   time.Duration // a room closes when its host goes quiet this long
	ClientTimeout time.Duration // a player is forgotten after this long without a packet
	AllowTTL      time.Duration // how long a player has to connect after looking a code up
	MaxRoomAge    time.Duration // rooms don't live forever
	Sweep         time.Duration // how often old rooms and players are cleaned up

	CreatesPerMinute int // per address
	LookupsPerMinute int // per address, keeps anyone from guessing codes
}

func DefaultConfig() Config {
	return Config{
		Bind:                  "0.0.0.0",
		ControlPort:           7700,
		PortMin:               7701,
		PortMax:               7900,
		MaxClients:            9,
		RoomsPerIP:            3,
		ClientRate:            64 * 1024,
		ClientPackets:         400,
		TotalRate:             3 * 1024 * 1024,
		TotalCreatesPerMinute: 120,
		BindTimeout:           10 * time.Second,
		HostTimeout:           45 * time.Second,
		ClientTimeout:         30 * time.Second,
		AllowTTL:              3 * time.Minute,
		MaxRoomAge:            12 * time.Hour,
		Sweep:                 2 * time.Second,
		CreatesPerMinute:      6,
		LookupsPerMinute:      20,
	}
}

type Server struct {
	cfg     Config
	control *net.UDPConn

	mu         sync.Mutex
	rooms      map[string]*Room // by room code
	freePorts  []int
	creates    map[netip.Addr]*window
	lookups    map[netip.Addr]*window
	allCreates window           // room creations by everyone, this minute
	asked      map[string]*Room // rooms by the pass that made them, so asking twice gives the same room
	secret     []byte           // signs the passes handed out before a room is made

	totalMu sync.Mutex
	total   bucket // everything the server carries, all rooms together

	relayed atomic.Int64
	done    chan struct{}
	wg      sync.WaitGroup
}

// window counts things per address per minute.
type window struct {
	start time.Time
	count int
}

func allow(m map[netip.Addr]*window, ip netip.Addr, limit int, now time.Time) bool {
	w := m[ip]
	if w == nil || now.Sub(w.start) >= time.Minute {
		m[ip] = &window{start: now, count: 1}
		return true
	}
	w.count++
	return w.count <= limit
}

// bucket caps how many bytes a player can push through per second, with room for short bursts.
type bucket struct {
	tokens float64
	last   time.Time
}

func (b *bucket) take(n int, rate float64, now time.Time) bool {
	if b.last.IsZero() {
		b.tokens = rate * 2
	} else {
		b.tokens += now.Sub(b.last).Seconds() * rate
		if b.tokens > rate*2 {
			b.tokens = rate * 2
		}
	}
	b.last = now
	if b.tokens < float64(n) {
		return false
	}
	b.tokens -= float64(n)
	return true
}

type client struct {
	id       uint16
	addr     netip.AddrPort
	seen     time.Time
	up       bucket // bytes
	down     bucket
	upPkts   bucket // packets
	downPkts bucket
}

// grant is what looking a room code up earns: so many new players from that address, for a short while.
type grant struct {
	left  int
	until time.Time
}

type Room struct {
	srv      *Server
	code     string
	token    string
	port     int
	conn     *net.UDPConn
	public   bool
	players  int // most players the host wants, counting the host
	mapID    string
	mapName  string
	mapBytes string // size of the host's map file, so a joiner can tell they have a different version
	hostName string
	creator  netip.Addr
	created  time.Time

	mu       sync.Mutex
	bound    bool
	host     netip.AddrPort
	hostSeen time.Time
	clients  map[netip.AddrPort]*client
	byID     map[uint16]*client
	nextID   uint16
	allowed  map[netip.Addr]*grant // addresses that looked the code up and haven't connected yet
	pass     string                // the pass this room was made with, empty for rooms made the old way
	closed   bool
}

func listen(bind string, port int) (*net.UDPConn, error) {
	addr, err := net.ResolveUDPAddr("udp4", net.JoinHostPort(bind, strconv.Itoa(port)))
	if err != nil {
		return nil, err
	}
	return net.ListenUDP("udp4", addr)
}

func NewServer(cfg Config) (*Server, error) {
	control, err := listen(cfg.Bind, cfg.ControlPort)
	if err != nil {
		return nil, fmt.Errorf("control port: %w", err)
	}
	s := &Server{
		cfg:     cfg,
		control: control,
		rooms:   map[string]*Room{},
		creates: map[netip.Addr]*window{},
		lookups: map[netip.Addr]*window{},
		asked:   map[string]*Room{},
		secret:  make([]byte, 32),
		done:    make(chan struct{}),
	}
	if _, err := rand.Read(s.secret); err != nil {
		control.Close()
		return nil, err
	}
	for p := cfg.PortMin; p <= cfg.PortMax; p++ {
		s.freePorts = append(s.freePorts, p)
	}
	s.wg.Add(2)
	go s.serveControl()
	go s.sweep()
	return s, nil
}

func (s *Server) ControlAddr() netip.AddrPort {
	return s.control.LocalAddr().(*net.UDPAddr).AddrPort()
}

func (s *Server) Stats() (rooms, players int, bytes int64) {
	s.mu.Lock()
	list := make([]*Room, 0, len(s.rooms))
	for _, r := range s.rooms {
		list = append(list, r)
	}
	s.mu.Unlock()
	for _, r := range list {
		r.mu.Lock()
		players += len(r.clients)
		r.mu.Unlock()
	}
	return len(list), players, s.relayed.Load()
}

func (s *Server) Close() {
	close(s.done)
	s.control.Close()
	s.mu.Lock()
	list := make([]*Room, 0, len(s.rooms))
	for _, r := range s.rooms {
		list = append(list, r)
	}
	s.mu.Unlock()
	for _, r := range list {
		s.closeRoom(r)
	}
	s.wg.Wait()
}

// carry reports whether the server as a whole still has room for n more bytes this moment.
func (s *Server) carry(n int, now time.Time) bool {
	s.totalMu.Lock()
	defer s.totalMu.Unlock()
	return s.total.take(n, float64(s.cfg.TotalRate), now)
}

// pass makes the short string a would-be host has to send back before a room is made for them. It proves
// they really are at the address they claim, and it costs the server nothing to hand out. A pass is good
// for the ten second slot it was made in and the one after.
func (s *Server) pass(from netip.AddrPort, slot int64) string {
	mac := hmac.New(sha256.New, s.secret)
	fmt.Fprintf(mac, "%s|%d", from, slot)
	return hex.EncodeToString(mac.Sum(nil))[:16]
}

func (s *Server) passOK(from netip.AddrPort, given string, now time.Time) bool {
	slot := now.Unix() / 10
	for _, sl := range []int64{slot, slot - 1} {
		if subtle.ConstantTimeCompare([]byte(given), []byte(s.pass(from, sl))) == 1 {
			return true
		}
	}
	return false
}

func unmap(a netip.AddrPort) netip.AddrPort {
	return netip.AddrPortFrom(a.Addr().Unmap(), a.Port())
}

// clean makes a name safe to pass around: no separators, no control characters, not too long.
func clean(s string, max int) string {
	var b strings.Builder
	n := 0
	for _, r := range strings.TrimSpace(s) {
		if r == '|' || r == unicode.ReplacementChar || unicode.IsControl(r) {
			continue
		}
		if n++; n > max {
			break
		}
		b.WriteRune(r)
	}
	return b.String()
}

func digits(s string, max int) string {
	if len(s) == 0 || len(s) > max {
		return "0"
	}
	for _, r := range s {
		if r < '0' || r > '9' {
			return "0"
		}
	}
	return s
}

func randomCode() string {
	n, err := rand.Int(rand.Reader, big.NewInt(90000))
	if err != nil {
		panic(err)
	}
	return strconv.Itoa(10000 + int(n.Int64()))
}

func randomToken() string {
	b := make([]byte, 8)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	return hex.EncodeToString(b)
}

// ---------------------------------------------------------------------------------------------
// Control port: make a room, look a code up, list public rooms, ping.
// ---------------------------------------------------------------------------------------------

func (s *Server) serveControl() {
	defer s.wg.Done()
	buf := make([]byte, maxPacket)
	for {
		n, from, err := s.control.ReadFromUDPAddrPort(buf)
		if err != nil {
			return
		}
		// Requests have to be padded out. With that, and replies never being longer than the request,
		// nobody can use this server to throw more traffic at someone else than they sent themselves.
		if n < minRequest || string(buf[:len(magic)]) != magic {
			continue
		}
		reply := s.handle(strings.TrimRight(string(buf[:n]), " \x00\r\n"), n, unmap(from), time.Now())
		if reply == "" {
			continue
		}
		if len(reply) > n {
			reply = reply[:n]
		}
		s.control.WriteToUDPAddrPort([]byte(reply), from)
	}
}

func (s *Server) handle(req string, size int, from netip.AddrPort, now time.Time) string {
	f := strings.Split(req, "|")
	if len(f) < 2 {
		return ""
	}
	switch f[1] {
	case "PING": // WM2R|PING|nonce
		if len(f) < 3 {
			return ""
		}
		s.mu.Lock()
		open, room := len(s.rooms), len(s.rooms)+len(s.freePorts)
		s.mu.Unlock()
		return fmt.Sprintf("WM2R|PONG|%s|%d|%d|%s", clean(f[2], 16), open, room, relayBuild)

	case "HOST": // WM2R|HOST|version|public 0 or 1|players|map number|host name|map name|pass|map file size
		if len(f) < 8 {
			return ""
		}
		if f[2] != protoVersion {
			return "WM2R|OLD"
		}
		// Current plugins ask twice: first with an empty pass, to be handed one, then again with it. Nothing
		// is set aside until the pass comes back, so asking from a made-up address gets nowhere. Asking again
		// with the same pass gives the same room, so a lost answer can simply be asked for again.
		// (The first plugin build sent no pass field at all. That still works, under the caps below.)
		pass := ""
		if len(f) >= 9 {
			if !s.passOK(from, f[8], now) {
				return "WM2R|TRY|" + s.pass(from, now.Unix()/10)
			}
			pass = f[8] + "|" + from.String()
			s.mu.Lock()
			made := s.asked[pass]
			s.mu.Unlock()
			if made != nil {
				return fmt.Sprintf("WM2R|ROOM|%s|%d|%s", made.code, made.port, made.token)
			}
		}
		players, _ := strconv.Atoi(f[4])
		if players < 2 {
			players = 2
		}
		if players > s.cfg.MaxClients+1 {
			players = s.cfg.MaxClients + 1
		}
		mapBytes := ""
		if len(f) >= 10 {
			mapBytes = digits(f[9], 12)
		}
		r, why := s.createRoom(from.Addr(), pass, f[3] == "1", players, digits(f[5], 9), mapBytes, clean(f[6], 32), clean(f[7], 48), now)
		if r == nil {
			return "WM2R|" + why
		}
		return fmt.Sprintf("WM2R|ROOM|%s|%d|%s", r.code, r.port, r.token)

	case "JOIN": // WM2R|JOIN|version|code
		if len(f) < 4 {
			return ""
		}
		if f[2] != protoVersion {
			return "WM2R|OLD"
		}
		s.mu.Lock()
		ok := allow(s.lookups, from.Addr(), s.cfg.LookupsPerMinute, now)
		r := s.rooms[f[3]]
		s.mu.Unlock()
		if !ok {
			return "WM2R|SLOW"
		}
		if r == nil {
			return "WM2R|NONE"
		}
		r.mu.Lock()
		defer r.mu.Unlock()
		if r.closed || !r.bound {
			return "WM2R|NONE"
		}
		if len(r.clients) >= r.players-1 {
			return "WM2R|BUSY"
		}
		// One lookup lets one new player in from this address. A second person in the same house looks the
		// code up too and gets their own.
		g := r.allowed[from.Addr()]
		if g == nil || now.After(g.until) {
			g = &grant{}
			r.allowed[from.Addr()] = g
		}
		if g.left < r.players {
			g.left++
		}
		g.until = now.Add(s.cfg.AllowTTL)
		return fmt.Sprintf("WM2R|GO|%d|%s|%d|%d|%s|%s|%s", r.port, r.mapID, len(r.clients)+1, r.players, r.hostName, r.mapName, r.mapBytes)

	case "LIST": // WM2R|LIST|version
		if len(f) < 3 {
			return ""
		}
		if f[2] != protoVersion {
			return "WM2R|OLD"
		}
		s.mu.Lock()
		ok := allow(s.lookups, from.Addr(), s.cfg.LookupsPerMinute, now)
		list := make([]*Room, 0, len(s.rooms))
		for _, r := range s.rooms {
			if r.public {
				list = append(list, r)
			}
		}
		s.mu.Unlock()
		if !ok {
			return "WM2R|SLOW"
		}
		var lines []string
		for _, r := range list {
			r.mu.Lock()
			if r.bound && !r.closed {
				lines = append(lines, fmt.Sprintf("%s|%s|%d|%d|%s|%s", r.code, r.mapID, len(r.clients)+1, r.players, r.hostName, r.mapName))
			}
			r.mu.Unlock()
		}
		// Only whole lines, and only as many as fit in a reply the size of the request.
		out := fmt.Sprintf("WM2R|ROOMS|%d", len(lines))
		for _, line := range lines {
			if len(out)+1+len(line) > size {
				break
			}
			out += "\n" + line
		}
		return out
	}
	return ""
}

func (s *Server) createRoom(ip netip.Addr, pass string, public bool, players int, mapID, mapBytes, hostName, mapName string, now time.Time) (*Room, string) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if !allow(s.creates, ip, s.cfg.CreatesPerMinute, now) {
		return nil, "SLOW"
	}
	if now.Sub(s.allCreates.start) >= time.Minute {
		s.allCreates = window{start: now}
	}
	if s.allCreates.count++; s.allCreates.count > s.cfg.TotalCreatesPerMinute {
		return nil, "FULL"
	}
	mine, waiting := 0, 0
	for _, r := range s.rooms {
		if r.creator == ip {
			mine++
		}
		if r.pass == "" {
			r.mu.Lock()
			if !r.bound {
				waiting++
			}
			r.mu.Unlock()
		}
	}
	if mine >= s.cfg.RoomsPerIP {
		return nil, "SLOW"
	}
	// Rooms asked for the old way come from an address nobody has checked. Only a handful may sit waiting
	// for their host at once, so a flood of made-up requests can't use up every port.
	if pass == "" && waiting >= 10 {
		return nil, "FULL"
	}

	// Try a few ports in case something else on the machine is sitting on one.
	for tries := 0; tries < 5 && len(s.freePorts) > 0; tries++ {
		i := int(time.Now().UnixNano() % int64(len(s.freePorts)))
		port := s.freePorts[i]
		conn, err := listen(s.cfg.Bind, port)
		if err != nil {
			continue
		}
		s.freePorts = append(s.freePorts[:i], s.freePorts[i+1:]...)
		code := randomCode()
		for s.rooms[code] != nil {
			code = randomCode()
		}
		r := &Room{
			srv: s, code: code, token: randomToken(), port: port, conn: conn,
			public: public, players: players, mapID: mapID, mapBytes: mapBytes, mapName: mapName, hostName: hostName,
			creator: ip, created: now, pass: pass,
			clients: map[netip.AddrPort]*client{}, byID: map[uint16]*client{}, allowed: map[netip.Addr]*grant{},
		}
		s.rooms[code] = r
		if pass != "" {
			s.asked[pass] = r
		}
		s.wg.Add(1)
		go r.serve()
		return r, ""
	}
	return nil, "FULL"
}

func (s *Server) closeRoom(r *Room) {
	r.mu.Lock()
	if r.closed {
		r.mu.Unlock()
		return
	}
	r.closed = true
	r.mu.Unlock()
	r.conn.Close()
	s.mu.Lock()
	if s.rooms[r.code] == r {
		delete(s.rooms, r.code)
		s.freePorts = append(s.freePorts, r.port)
	}
	if r.pass != "" && s.asked[r.pass] == r {
		delete(s.asked, r.pass)
	}
	s.mu.Unlock()
}

// sweep closes rooms whose host left and forgets players who stopped sending.
func (s *Server) sweep() {
	defer s.wg.Done()
	tick := time.NewTicker(s.cfg.Sweep)
	defer tick.Stop()
	for {
		select {
		case <-s.done:
			return
		case now := <-tick.C:
			s.mu.Lock()
			list := make([]*Room, 0, len(s.rooms))
			for _, r := range s.rooms {
				list = append(list, r)
			}
			for ip, w := range s.creates {
				if now.Sub(w.start) >= time.Minute {
					delete(s.creates, ip)
				}
			}
			for ip, w := range s.lookups {
				if now.Sub(w.start) >= time.Minute {
					delete(s.lookups, ip)
				}
			}
			s.mu.Unlock()

			for _, r := range list {
				r.mu.Lock()
				dead := now.Sub(r.created) > s.cfg.MaxRoomAge ||
					(!r.bound && now.Sub(r.created) > s.cfg.BindTimeout) ||
					(r.bound && now.Sub(r.hostSeen) > s.cfg.HostTimeout)
				for addr, c := range r.clients {
					if now.Sub(c.seen) > s.cfg.ClientTimeout {
						delete(r.clients, addr)
						delete(r.byID, c.id)
					}
				}
				for ip, g := range r.allowed {
					if g.left <= 0 || now.After(g.until) {
						delete(r.allowed, ip)
					}
				}
				r.mu.Unlock()
				if dead {
					s.closeRoom(r)
				}
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Room port: game packets between the players and the host.
// ---------------------------------------------------------------------------------------------

func (r *Room) serve() {
	defer r.srv.wg.Done()
	rate := float64(r.srv.cfg.ClientRate)
	pkts := float64(r.srv.cfg.ClientPackets)
	// One byte bigger than the biggest thing that's allowed, so a packet that's too long shows up as too
	// long and gets dropped. Without the spare byte it would arrive cut short and be passed on broken.
	buf := make([]byte, maxPacket+frameBytes+1)
	out := make([]byte, maxPacket+frameBytes)
	for {
		n, from, err := r.conn.ReadFromUDPAddrPort(buf)
		if err != nil {
			return
		}
		from = unmap(from)
		pkt := buf[:n]
		now := time.Now()

		// The host's plugin checking in, or closing the room. Needs the room's secret token.
		if n >= len(magic) && string(pkt[:len(magic)]) == magic {
			r.hostMessage(pkt, from, now)
			continue
		}

		r.mu.Lock()
		if !r.bound || r.closed {
			r.mu.Unlock()
			continue
		}

		// Host -> one player. The host says which player with the two bytes after the marker.
		if from == r.host {
			if n < frameBytes || n > maxPacket+frameBytes || pkt[0] != dataByte {
				r.mu.Unlock()
				continue
			}
			r.hostSeen = now
			c := r.byID[uint16(pkt[1])<<8|uint16(pkt[2])]
			if c == nil || !c.downPkts.take(1, pkts, now) || !c.down.take(n-frameBytes, rate, now) {
				r.mu.Unlock()
				continue
			}
			to := c.addr
			r.mu.Unlock()
			if !r.srv.carry(n-frameBytes, now) {
				continue
			}
			r.conn.WriteToUDPAddrPort(pkt[frameBytes:], to)
			r.srv.relayed.Add(int64(n - frameBytes))
			continue
		}

		// Player -> host. A new player only gets in if their address looked the room code up, and each
		// lookup is good for one player.
		if n > maxPacket {
			r.mu.Unlock()
			continue
		}
		c := r.clients[from]
		if c == nil {
			g := r.allowed[from.Addr()]
			if g == nil || g.left <= 0 || now.After(g.until) || len(r.clients) >= r.players-1 {
				r.mu.Unlock()
				continue
			}
			g.left--
			for r.nextID++; r.byID[r.nextID] != nil; r.nextID++ {
			}
			c = &client{id: r.nextID, addr: from}
			r.clients[from] = c
			r.byID[c.id] = c
		}
		c.seen = now
		if !c.upPkts.take(1, pkts, now) || !c.up.take(n, rate, now) {
			r.mu.Unlock()
			continue
		}
		host, id := r.host, c.id
		r.mu.Unlock()
		if !r.srv.carry(n, now) {
			continue
		}

		out[0], out[1], out[2] = dataByte, byte(id>>8), byte(id)
		copy(out[frameBytes:], pkt)
		r.conn.WriteToUDPAddrPort(out[:frameBytes+n], host)
		r.srv.relayed.Add(int64(n))
	}
}

func (r *Room) hostMessage(pkt []byte, from netip.AddrPort, now time.Time) {
	f := strings.Split(strings.TrimRight(string(pkt), " \x00\r\n"), "|")
	if len(f) < 3 || subtle.ConstantTimeCompare([]byte(f[2]), []byte(r.token)) != 1 {
		return
	}
	switch f[1] {
	case "BIND": // WM2R|BIND|token, sent every couple of seconds. Wherever it comes from is where the host is.
		r.mu.Lock()
		r.bound = true
		r.host = from
		r.hostSeen = now
		players := len(r.clients) + 1
		r.mu.Unlock()
		r.conn.WriteToUDPAddrPort([]byte("WM2R|OK|"+strconv.Itoa(players)), from)
	case "CLOSE": // WM2R|CLOSE|token
		r.srv.closeRoom(r)
	}
}
