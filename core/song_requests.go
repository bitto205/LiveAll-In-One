package core

import (
	"encoding/json"
	"math"
	"slices"
	"strconv"
	"strings"
	"sync"
)

const songRequestGiftKey = "memo.song_request.gift"
const songRequestStateKey = "memo.song_request.state"

type songRequest struct {
	ID    string `json:"id"`
	Title string `json:"title"`
	User  string `json:"user"`
}

type songRequestState struct {
	Revision int64            `json:"revision"`
	Credits  map[string]int64 `json:"credits"`
	Queue    []songRequest    `json:"queue"`
}

type songRequests struct {
	mu    sync.Mutex
	gift  string
	state songRequestState
}

func (s *songRequests) load(config *ConfigStore) error {
	cfg, err := config.ReadAll()
	if err != nil {
		return err
	}
	s.gift, _ = cfg[songRequestGiftKey].(string)
	if raw, ok := cfg[songRequestStateKey]; ok {
		data, err := json.Marshal(raw)
		if err != nil {
			return err
		}
		var state songRequestState
		if err := json.Unmarshal(data, &state); err != nil {
			return err
		}
		s.state = state
	}
	return nil
}

func (s *songRequests) setGift(gift string) {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.gift = strings.TrimSpace(gift)
}

func songRequestTitle(content string) string {
	const prefix = "点歌"
	rest, ok := strings.CutPrefix(content, prefix)
	if !ok || rest == "" || (rest[0] != ' ' && !strings.HasPrefix(rest, "　")) {
		return ""
	}
	return strings.TrimSpace(rest)
}

func (s *songRequests) accept(config *ConfigStore, msg map[string]any) (Envelope, error) {
	kind, _ := msg["type"].(string)
	if kind != "gift" && kind != "chat" {
		return nil, nil
	}
	uid, _ := msg["user_id"].(string)
	if uid == "" {
		return nil, nil
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	next := s.state
	credit := next.Credits[uid]
	switch kind {
	case "gift":
		gift, _ := msg["gift"].(string)
		if s.gift == "" || strings.TrimSpace(gift) != s.gift {
			return nil, nil
		}
		count := int64(max(1, toInt(msg["count"])))
		credit += min(count, math.MaxInt64-credit)
	case "chat":
		content, _ := msg["content"].(string)
		title := songRequestTitle(content)
		user, _ := msg["user"].(string)
		if credit <= 0 || title == "" || strings.TrimSpace(user) == "" {
			return nil, nil
		}
		next.Revision++
		next.Queue = append(slices.Clone(next.Queue), songRequest{
			ID: strconv.FormatInt(next.Revision, 10), Title: title, User: user,
		})
		credit--
	}
	next.Credits = make(map[string]int64, len(next.Credits)+1)
	for key, value := range s.state.Credits {
		next.Credits[key] = value
	}
	if credit == 0 {
		delete(next.Credits, uid)
	} else {
		next.Credits[uid] = credit
	}
	if err := s.save(config, next); err != nil {
		return nil, err
	}
	if kind == "chat" {
		return s.snapshotLocked(), nil
	}
	return nil, nil
}

func (s *songRequests) complete(config *ConfigStore, id string) (Envelope, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	for i, item := range s.state.Queue {
		if item.ID != id {
			continue
		}
		next := s.state
		next.Queue = slices.Delete(slices.Clone(next.Queue), i, i+1)
		next.Revision++
		if err := s.save(config, next); err != nil {
			return nil, err
		}
		break
	}
	return s.snapshotLocked(), nil
}

func (s *songRequests) save(config *ConfigStore, next songRequestState) error {
	if err := config.Set(songRequestStateKey, next); err != nil {
		return err
	}
	s.state = next
	return nil
}

func (s *songRequests) snapshot() Envelope {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.snapshotLocked()
}

func (s *songRequests) snapshotLocked() Envelope {
	return Envelope{"op": OpSongRequestQueue, "revision": s.state.Revision, "items": slices.Clone(s.state.Queue)}
}
