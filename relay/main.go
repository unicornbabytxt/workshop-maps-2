// wm2-relay: the room server behind "Play with friends" in Workshop Maps 2.0.
//
// Rocket League can host a match on a player's own PC, but friends can only reach it if the host's router
// lets them in. This server sits in the middle instead: the host's plugin opens a connection out to it,
// friends connect to it like it was the host, and it passes the game's packets back and forth.
// It never looks inside those packets and keeps nothing on disk.
//
// One UDP port (the control port) answers short questions: make a room, look a room code up, list public
// rooms, ping. Every room then gets a UDP port of its own for the game traffic. See PROTOCOL.md.
package main

import (
	"flag"
	"log"
	"os"
	"os/signal"
	"strconv"
	"strings"
	"syscall"
	"time"
)

func main() {
	cfg := DefaultConfig()
	ports := flag.String("ports", "7701-7900", "UDP ports handed out to rooms, one each")
	flag.StringVar(&cfg.Bind, "bind", cfg.Bind, "address to listen on")
	flag.IntVar(&cfg.ControlPort, "control", cfg.ControlPort, "UDP port for making and finding rooms")
	flag.IntVar(&cfg.MaxClients, "max-players", cfg.MaxClients, "most players that can join one room")
	flag.IntVar(&cfg.RoomsPerIP, "rooms-per-ip", cfg.RoomsPerIP, "most rooms one address can have open")
	flag.IntVar(&cfg.ClientRate, "rate", cfg.ClientRate, "bytes per second each player may send and receive")
	flag.Parse()

	lo, hi, ok := strings.Cut(*ports, "-")
	var err1, err2 error
	cfg.PortMin, err1 = strconv.Atoi(lo)
	cfg.PortMax, err2 = strconv.Atoi(hi)
	if !ok || err1 != nil || err2 != nil || cfg.PortMin > cfg.PortMax {
		log.Fatalf("-ports wants a range like 7701-7900, got %q", *ports)
	}

	srv, err := NewServer(cfg)
	if err != nil {
		log.Fatal(err)
	}
	log.Printf("wm2-relay listening: control %s, room ports %d-%d", srv.ControlAddr(), cfg.PortMin, cfg.PortMax)

	// A line a minute with totals only. Player addresses are never written to the log.
	go func() {
		for range time.Tick(time.Minute) {
			rooms, players, bytes := srv.Stats()
			log.Printf("rooms=%d players=%d relayed=%dMB", rooms, players, bytes/1_000_000)
		}
	}()

	stop := make(chan os.Signal, 1)
	signal.Notify(stop, syscall.SIGINT, syscall.SIGTERM)
	<-stop
	srv.Close()
}
