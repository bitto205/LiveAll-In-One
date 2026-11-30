package main

import (
	"bytes"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/x509"
	"encoding/binary"
	"encoding/pem"
	"io"
	"net"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestInvalidCAKeyReturnsError(t *testing.T) {
	dir := t.TempDir()
	certPath, keyPath := filepath.Join(dir, "ca.crt"), filepath.Join(dir, "ca.key")
	if err := generateCA(certPath, keyPath); err != nil {
		t.Fatal(err)
	}
	if _, _, err := parseCAFiles(certPath, keyPath); err != nil {
		t.Fatal(err)
	}
	otherCert, otherKey := filepath.Join(dir, "other.crt"), filepath.Join(dir, "other.key")
	if err := generateCA(otherCert, otherKey); err != nil {
		t.Fatal(err)
	}
	if _, _, err := parseCAFiles(certPath, otherKey); err == nil {
		t.Fatal("mismatched key accepted")
	}
	ecKey, err := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	der, err := x509.MarshalPKCS8PrivateKey(ecKey)
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(keyPath, pem.EncodeToMemory(&pem.Block{Type: "PRIVATE KEY", Bytes: der}), 0600); err != nil {
		t.Fatal(err)
	}
	if _, _, err := parseCAFiles(certPath, keyPath); err == nil {
		t.Fatal("non-RSA key accepted")
	}
}

func TestListenEndpointsRefusesSplitOwnership(t *testing.T) {
	occupied, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	defer occupied.Close()
	free, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	addr := free.Addr().String()
	free.Close()
	if _, _, err := listenEndpoints(addr, occupied.Addr().String()); err == nil {
		t.Fatal("must reject occupied IPC endpoint")
	}
	reclaimed, err := net.Listen("tcp", addr)
	if err != nil {
		t.Fatalf("proxy port leaked after failed IPC bind: %v", err)
	}
	reclaimed.Close()
	if _, _, err := listenEndpoints(occupied.Addr().String(), "127.0.0.1:0"); err == nil {
		t.Fatal("must reject occupied proxy endpoint")
	}
}

func TestMissingCAFallsBackWithoutPanic(t *testing.T) {
	cert, key := caCert, caKey
	caCert, caKey = nil, nil
	defer func() { caCert, caKey = cert, key }()
	if _, err := leafCert("webcast.example.test"); err == nil {
		t.Fatal("expected missing CA error")
	}
}

func TestMalformedWSFrame(t *testing.T) {
	for _, frame := range [][]byte{{0x82, 126, 1}, {0x82, 127, 1, 2}} {
		if _, _, _, err := readWSFrame(bytes.NewReader(frame)); err == nil {
			t.Fatal("truncated length accepted")
		}
	}
	frame := []byte{0x82, 127, 0, 0, 0, 0, 0, 0, 0, 0}
	binary.BigEndian.PutUint64(frame[2:], 1<<63)
	if _, _, _, err := readWSFrame(bytes.NewReader(frame)); err == nil {
		t.Fatal("unbounded allocation accepted")
	}
}

func TestIPCStalledClientDoesNotBlockProxy(t *testing.T) {
	writer, reader := net.Pipe()
	defer reader.Close()
	defer writer.Close()
	ipc := &ipcServer{conn: writer}
	done := make(chan struct{})
	go func() { ipc.push([]byte("frame")); close(done) }()
	select {
	case <-done:
	case <-time.After(3 * time.Second):
		t.Fatal("stalled Core blocked proxy relay")
	}
	if ipc.conn != nil {
		t.Fatal("timed-out client not detached")
	}
}

func TestIPCListenerClosureStopsServe(t *testing.T) {
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	ipc := &ipcServer{}
	done := make(chan struct{})
	go func() { ipc.serve(ln); close(done) }()
	ln.Close()
	select {
	case <-done:
	case <-time.After(time.Second):
		t.Fatal("closed listener loops forever")
	}
}

func TestOversizedProxyHeaderIsClosed(t *testing.T) {
	client, server := net.Pipe()
	defer client.Close()
	done := make(chan struct{})
	go func() { handleConn(server, &ipcServer{}); close(done) }()
	client.SetDeadline(time.Now().Add(3 * time.Second))
	_, _ = io.WriteString(client, "CONNECT example.test:443 HTTP/1.1\r\n"+string(bytes.Repeat([]byte("a"), 65537)))
	select {
	case <-done:
	case <-time.After(time.Second):
		t.Fatal("oversized header not rejected")
	}
}
