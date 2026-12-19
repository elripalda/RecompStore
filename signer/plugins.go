package main

// RecompLauncher's plugin list: for each plugin whose download changed since the last list signed,
// the version it goes from and to, the zip's SHA-256, and the commit and pull request it was built
// from. That's what to check before signing, so it's put in front of you, worked out here from the
// exact bytes about to be signed.

import (
	"encoding/json"
	"regexp"
	"sort"
	"strings"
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
}

type pluginEntry struct {
	ID      string `json:"id"`
	Name    string `json:"name"`
	Version string `json:"version"`
	SHA256  string `json:"sha256"`
	Commit  string `json:"commit"`
	PR      string `json:"pr"`
	Pulled  []struct {
		Version string `json:"version"`
		Reason  string `json:"reason"`
	} `json:"pulled"`
}

const launcherRepo = "https://github.com/elripalda/RecompLauncher"

var (
	commitRe = regexp.MustCompile(`^[0-9a-f]{40}$`)
	prRe     = regexp.MustCompile(`^` + regexp.QuoteMeta(launcherRepo) + `/pull/[0-9]+$`)
)

func pluginEntries(b []byte) map[string]pluginEntry {
	var l struct {
		Plugins []pluginEntry `json:"plugins"`
	}
	out := map[string]pluginEntry{}
	if json.Unmarshal(b, &l) != nil {
		return out
	}
	for _, e := range l.Plugins {
		out[e.ID] = e
	}
	return out
}

func pulledText(e pluginEntry) []string {
	var out []string
	for _, p := range e.Pulled {
		out = append(out, p.Version+": "+p.Reason)
	}
	return out
}

// PluginChanges lists the plugins whose version or zip changed, were added, or were taken out.
func PluginChanges(before, after []byte) []PluginLine {
	old, now := pluginEntries(before), pluginEntries(after)
	var out []PluginLine
	for id, e := range now {
		o, had := old[id]
		if had && o.Version == e.Version && o.SHA256 == e.SHA256 && strings.Join(pulledText(o), "\n") == strings.Join(pulledText(e), "\n") {
			continue
		}
		line := PluginLine{ID: id, Name: e.Name, From: o.Version, To: e.Version, SHA256: e.SHA256, Pulled: pulledText(e)}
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
	return out
}
