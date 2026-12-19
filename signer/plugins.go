package main

// RecompLauncher's plugin list: for each plugin whose download changed since the last list signed,
// the version it goes from and to, the zip's SHA-256, and the commit and pull request it was built
// from. That's what to check before signing, so it's put in front of you, worked out here from the
// exact bytes about to be signed.

import (
	"encoding/json"
	"regexp"
	"slices"
	"sort"
)

type PluginLine struct {
	ID, Name string
	From, To string // versions; "" when it's new, or has no download now
	SHA256   string
	Commit   string // a link to the RecompLauncher commit, or ""
	PR       string // a link to the merged pull request, or ""
	// Every change on RecompLauncher between the last signed version's commit and this one, or "".
	// A pull request that changed the plugin's files without bumping its version is only seen here.
	Compare string
	Pulled  []string
	// Versions pulled in the last signed list that this one no longer pulls.
	Unpulled []string
	// The list now marks it default: every launcher installs it and turns it on, once.
	DefaultOn bool
	// The last signed list marked it default and this one doesn't.
	DefaultOff bool
}

type pluginEntry struct {
	ID      string        `json:"id"`
	Name    string        `json:"name"`
	Version string        `json:"version"`
	SHA256  string        `json:"sha256"`
	Commit  string        `json:"commit"`
	PR      string        `json:"pr"`
	Pulled  []pulledEntry `json:"pulled"`
	Default bool          `json:"default"`
}

type pulledEntry struct {
	Version string `json:"version"`
	Reason  string `json:"reason"`
}

const launcherRepo = "https://github.com/elripalda/RecompLauncher"

var (
	commitRe = regexp.MustCompile(`^[0-9a-f]{40}$`)
	prRe     = regexp.MustCompile(`^` + regexp.QuoteMeta(launcherRepo) + `/pull/[0-9]+$`)
)

// pluginEntries reads a list's plugins by id. No list (nothing signed before) has none. A list that
// can't be read is an error, so the card says so instead of showing no changes.
func pluginEntries(b []byte) (map[string]pluginEntry, error) {
	out := map[string]pluginEntry{}
	if len(b) == 0 {
		return out, nil
	}
	var l struct {
		Plugins []pluginEntry `json:"plugins"`
	}
	if err := json.Unmarshal(b, &l); err != nil {
		return nil, err
	}
	for _, e := range l.Plugins {
		out[e.ID] = e
	}
	return out, nil
}

func pulledText(list []pulledEntry) []string {
	var out []string
	for _, p := range list {
		out = append(out, p.Version+": "+p.Reason)
	}
	return out
}

// unpulled lists what the last signed list pulled that the new one doesn't, so taking a pull back
// is shown, not only a changed field name.
func unpulled(before, after []pulledEntry) []string {
	var gone []pulledEntry
	for _, p := range before {
		// By version only: a pull whose reason was reworded is still a pull.
		still := slices.ContainsFunc(after, func(q pulledEntry) bool { return q.Version == p.Version })
		if !still {
			gone = append(gone, p)
		}
	}
	return pulledText(gone)
}

// PluginChanges lists the plugins whose version, zip, pulled versions or default changed, were
// added, or were taken out. An error when either list's plugins can't be read (a site bug, such as
// a field of the wrong type): then nothing here can be trusted.
func PluginChanges(before, after []byte) ([]PluginLine, error) {
	old, err := pluginEntries(before)
	if err != nil {
		return nil, err
	}
	now, err := pluginEntries(after)
	if err != nil {
		return nil, err
	}
	var out []PluginLine
	for id, e := range now {
		o, had := old[id]
		if had && o.Version == e.Version && o.SHA256 == e.SHA256 && slices.Equal(o.Pulled, e.Pulled) && o.Default == e.Default {
			continue
		}
		line := PluginLine{ID: id, Name: e.Name, From: o.Version, To: e.Version, SHA256: e.SHA256, Pulled: pulledText(e.Pulled)}
		line.Unpulled = unpulled(o.Pulled, e.Pulled)
		line.DefaultOn = e.Default && !o.Default
		line.DefaultOff = o.Default && !e.Default
		// Links only to RecompLauncher itself, whatever the list says.
		if commitRe.MatchString(e.Commit) {
			line.Commit = launcherRepo + "/commit/" + e.Commit
		}
		if prRe.MatchString(e.PR) {
			line.PR = e.PR
		}
		if commitRe.MatchString(o.Commit) && commitRe.MatchString(e.Commit) && o.Commit != e.Commit {
			line.Compare = launcherRepo + "/compare/" + o.Commit + "..." + e.Commit
		}
		out = append(out, line)
	}
	for id, o := range old {
		if _, still := now[id]; !still {
			out = append(out, PluginLine{ID: id, Name: o.Name, From: o.Version})
		}
	}
	sort.Slice(out, func(i, j int) bool { return out[i].ID < out[j].ID })
	return out, nil
}
