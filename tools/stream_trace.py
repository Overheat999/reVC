"""Summarize a Windows StreamTrace CSV (Python 3.10+, standard library only)."""
import argparse
import csv
import math
import sys
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from typing import NamedTuple


HEADER = "us,frame,event,id,gen,wall_us,self_us,x,y,z,w".split(",")
LOADERS = {"dff_atomic", "dff_clump", "dff_start", "dff_finish", "txd_load", "txd_start", "txd_finish", "texture"}
PHASES = ("stream", "snapshot", "load_all", "wait", "inline_read", "convert", "finish",
          "texture", "instance", "draw", "list", "pre", "scene", "submit_frame", "show", "previous",
          "tidy", "splash", "replay_clear", "collision", "script_sync")
SPANS = LOADERS | set(PHASES) | {"idle", "game", "enqueue", "release", "select", "txd_scan", "anim_scan",
                               "island", "pump", "sectors", "channel", "flush", "space", "load_scene",
                               "peds", "cars", "spawn_cars"}
KINDS = ("DFF", "TXD", "COL", "ANIM")
LEVELS = {0: "GENERIC", 1: "BEACH", 2: "MAINLAND"}
TIERS = {0: "LOW", 1: "MEDIUM", 2: "HIGH"}


class Event(NamedTuple):
    us: int
    frame: int
    tag: str
    asset: int
    gen: int
    wall: int
    own: int
    x: int
    y: int
    z: int
    w: int


@dataclass(slots=True)
class Batch:
    submit: Event
    source: Event | None = None
    slots: list[Event] = field(default_factory=list)
    io: Event | None = None


@dataclass(slots=True)
class Life:
    request: Event
    world: int
    binding: tuple[int, int, int] | None = None
    submitted: int = 0
    ready: Event | None = None
    instance: int | None = None
    draw: int | None = None
    removed: Event | None = None
    conversion: int = 0
    rejected: bool = False
    empty: bool = False


def require(condition, message):
    if not condition:
        raise ValueError(message)


def percentile(ordered, percent):
    return ordered[math.ceil(len(ordered) * percent / 100) - 1]


def timings(samples):
    if not samples:
        return "n/a"
    ordered = sorted(samples)
    return (f"n={len(samples)} p95={percentile(ordered, 95)/1000:.3f} "
            f"p99={percentile(ordered, 99)/1000:.3f} max={ordered[-1]/1000:.3f} ms")


def ratio(numerator, denominator):
    return f"{100*numerator/denominator:.2f}%" if denominator else "n/a"


def long_frames(gaps, limit):
    count = run = longest = 0
    for gap in gaps:
        if gap > limit:
            count += 1
            run += 1
            longest = max(longest, run)
        else:
            run = 0
    return count, longest


def pacing(frames, budget):
    gaps = [f["gap"] for f in frames]
    if not gaps or not sum(gaps):
        return "n/a"
    worst = sorted(gaps, reverse=True)[:math.ceil(len(gaps)/100)]
    count15, longest15 = long_frames(gaps, 1.5 * budget)
    count2, longest2 = long_frames(gaps, 2 * budget)
    excess = sum(max(0, gap - budget) for gap in gaps)
    near = "n/a"
    if any(f["candidates"] for f in frames):
        near = " ".join(f"{key}={sum(1 for f in frames if f[key])}f/"
                        f"{sum(f['gap'] for f in frames if f[key])/1000:.3f}ms" for key in ("near", "buildings"))
    return (f"{timings(gaps)} avg_fps={1e6*len(gaps)/sum(gaps):.2f} 1%low={1e6*len(worst)/sum(worst):.2f} "
            f">1.5x={count15} >2x={count2} >50ms={sum(g > 50000 for g in gaps)} "
            f">100ms={sum(g > 100000 for g in gaps)} run>1.5x={longest15} run>2x={longest2} "
            f"excess={excess/1000:.3f}ms visibility_proxy: {near}")


def classify(entries, layout, near, polled, frame):
    """Only evidence at island entry. A script flag or a poll is not a synchronous wait."""
    roles = {}
    for e in entries:
        if layout.y <= e.asset < layout.z:
            role = "COL"
        elif polled.get((e.asset, e.gen), -2) >= frame - 1:
            role = "polled"
        elif e.x & 2:
            role = "script_held"
        elif e.y in (1, 2):
            role = "actor"
        elif near.get(e.asset, -2) >= frame - 1:
            role = "near"
        else:
            role = "protected_or_unknown" if e.x or e.y < 0 else "ordinary_candidate"
        roles[e.asset] = role
    # Even an unflagged TXD may be shared by several models in different classes.
    for role in ("protected_or_unknown", "near", "actor", "script_held", "polled"):
        for e in entries:
            if roles[e.asset] == role:
                for dep in (e.z, e.w):
                    if dep in roles and roles[dep] not in ("polled", "script_held"):
                        roles[dep] = role + "_dep"
    return Counter(roles[e.asset] for e in entries if e.tag == "queued")


class Capture:
    def __init__(self):
        self.count = Counter()
        self.wall = Counter()
        self.own = Counter()
        self.stats = Counter()
        self.samples = defaultdict(list)
        self.world = 0
        self.life = {}
        self.pending = {}
        self.frames = []
        self.current = Counter()
        self.crossings = []
        self.near = {}
        self.polled = {}
        self.entries = []
        self.tier = self.snapshot = None
        self.sources = Counter()
        self.reasons = Counter()
        self.settings = {}
        self.pacing_modes = Counter()
        self.tail = set()
        self.memory = []
        self.warnings = []

    def transfer(self, e):
        t = e.x
        if e.tag == "submit":
            require(t == self.count["submit"] and e.z > 0, "invalid submit ticket/size")
            self.pending[t] = Batch(e)
            self.stats["worker"] += e.w
            return
        require(t in self.pending, f"orphan or duplicate ticket {t}")
        batch = self.pending[t]
        start = batch.submit
        if e.tag == "source":
            require(batch.source is None, "duplicate source")
            batch.source = e
            self.stats["retries"] += e.w in (19, 20)
            if e.w in (18, 20):
                self.stats["sync_batches"] += 1
                if e.frame:
                    self.current["sync_batches"] += 1
        elif e.tag == "read":
            require(batch.source and not batch.io and 0 <= e.y < 4 and e.z > 0 and
                    0 <= e.w <= start.z - e.z, "invalid read slot")
            for prev in batch.slots:
                require(e.y != prev.y and (e.w >= prev.w + prev.z or prev.w >= e.w + e.z),
                        "overlapping or duplicate read slots")
            batch.slots.append(e)
        elif e.tag == "io":
            require(batch.source and not batch.io and e.y == start.y and e.us >= start.us and not e.own,
                    "invalid I/O completion")
            batch.io = e
        else:
            io, source = batch.io, batch.source
            if not io or not source or e.us < io.us + io.wall:
                raise ValueError("missing or late I/O completion")
            del self.pending[t]
            self.samples["submit->io"].append(io.us - start.us)
            self.samples["io"].append(io.wall)
            self.samples["io_end->observed"].append(e.us - io.us - io.wall)
            if io.z != 0:
                self.stats["io_errors"] += 1
                return
            self.stats["successful_sectors"] += start.z
            if source.w in (18, 20):
                self.stats["sync_read_files"] += len(batch.slots)
                if e.frame:
                    self.current["sync_read_files"] += len(batch.slots)
            for slot in batch.slots:
                if not slot.gen:
                    continue
                item = self.life[slot.gen]
                require(item.binding is None and start.us >= item.request.us, "duplicate/early successful read")
                item.binding = (source.y, source.z + slot.w, slot.z)
                item.submitted = start.us

    def resource(self, e):
        if e.tag == "request":
            require(e.gen == len(self.life) + 1 and 0 <= e.asset < self.layout.w, "bad request generation")
            self.life[e.gen] = Life(e, self.world)
            self.sources[e.y] += 1
        if e.tag == "remove":
            self.near.pop(e.asset, None)
            self.polled.pop((e.asset, e.gen), None)
            self.reasons[e.z] += 1
        if not e.gen:
            return
        item = self.life.get(e.gen)
        if not item or item.request.asset != e.asset:
            raise ValueError(f"unmatched resource {e.asset}:{e.gen}")
        if e.tag == "ready":
            require(not item.ready and not item.removed and e.us >= item.request.us, "invalid ready")
            item.ready = e
        elif e.tag == "remove":
            require(not item.removed, "duplicate remove")
            item.removed = e
        elif e.tag == "empty":
            item.empty = True
        elif e.tag in ("convert", "finish") or e.tag in LOADERS:
            item.conversion += e.own
            if e.tag in ("convert", "finish") and not e.x:
                item.rejected = True
        elif e.tag == "draw" or (e.tag == "instance" and e.x):
            require(item.ready and item.ready.us <= e.us and getattr(item, e.tag) is None,
                    "invalid first instance/draw")
            setattr(item, e.tag, e.us)

    def crossing(self, e):
        if e.tag == "tier":
            require(self.tier is None and e.x in TIERS, "bad island tier")
            self.tier = e.x
        elif e.tag == "snapshot":
            queued = sum(it.tag == "queued" for it in self.entries)
            require(e.x == queued and e.y == len(self.entries) - queued, "bad queue snapshot")
            self.snapshot = (e, classify(self.entries, self.layout, self.near, self.polled, e.frame))
            self.entries.clear()
        elif e.tag == "island":
            if self.tier is None or not self.snapshot:
                raise ValueError("missing island snapshot")
            snap, roles = self.snapshot
            require(snap.frame == e.frame, "snapshot and crossing in different frames")
            if e.z != snap.x:
                self.warnings.append(f"frame {e.frame}: reported queue {e.z} differs from snapshot {snap.x}")
            self.crossings.append((e, self.tier, snap, roles))
            self.tier = self.snapshot = None
        else:
            self.entries.append(e)

    def record(self, e):
        k, f, stats = e.tag, self.current, self.stats
        self.count[k] += 1
        if e.frame:
            require(e.frame == len(self.frames) + 1, "non-contiguous frame")
        if e.gen or k in ("request", "remove"):
            self.resource(e)
        if k in SPANS:
            self.wall[k] += e.wall
            self.own[k] += e.own
            if e.frame and k in PHASES:
                f[k] += e.wall
            if e.frame:
                stats["main_self"] += e.own
                if k in ("wait", "inline_read"):
                    stats["wait_self"] += e.own
        if k in ("submit", "source", "read", "io", "observed"):
            self.transfer(e)
        elif k in ("tier", "snapshot", "queued", "slot_0", "slot_1", "island"):
            self.crossing(e)
        elif k in ("performance", "display_options"):
            require(k not in self.settings and not e.frame, "bad performance header")
            self.settings[k] = e[7:]
        elif k == "pace":
            self.pacing_modes[e[7:]] += 1
        elif k in ("island_tail", "tail_parent"):
            self.tail.add((e.asset, e.gen))
            f[k] += 1
        elif k in ("tail_ready", "tail_drop"):
            stats["tail_unpaired"] += (e.asset, e.gen) not in self.tail
            self.tail.discard((e.asset, e.gen))
            stats["tail_max_ms"] = max(stats["tail_max_ms"], e.x)
        elif k == "evict_choice":
            stats["alternate"] += e.x >= 0 and e.x != e.asset
            stats["no_victim"] += e.x < 0
            stats["evict_scanned"] += e.y
        elif k == "rotation_tick":
            stats["vehicle_ms" if e.x else "ped_ms"] += e.y
        elif k == "rotation":
            stats["vehicle_turns" if e.x else "ped_turns"] += 1
        elif k == "fade_full" and e.x >= 0:
            self.samples["fade_game_ms"].append(e.x)
        elif k in ("reset", "reinit"):
            self.world += 1
            self.near.clear()
            self.polled.clear()
            stats["tail_interrupted"] += len(self.tail)
            self.tail.clear()
        elif k == "near":
            self.near[e.asset] = e.frame
            stats["tail_near"] += (e.asset, e.gen) in self.tail
        elif k == "script_poll":
            self.polled[e.asset, e.gen] = e.frame
        elif k in ("select", "txd_scan", "anim_scan"):
            stats[k + "_nodes"] += e.x
            if k != "select":
                require(0 <= e.y <= 8, "dependency scan exceeds two channels")
                stats[k + "_slots"] += e.y
        elif k in ("peds", "cars"):
            stats[k + "_allowed"] += e.x != 0
            stats[k + "_forced"] += e.x == 2
            stats[k + "_max_skip"] = max(stats[k + "_max_skip"], e.z)
            stats[k + "_max_count"] = max(stats[k + "_max_count"], e.w)
        elif k == "collision":
            stats["col_missing"] += not (e.x and e.y)
        elif k in ("convert", "finish") and not e.x:
            stats["rejected"] += 1
        elif k == "load_all":
            stats["sync_failed"] += not e.w
        elif k == "texture":
            stats["texture_errors"] += not e.y
            stats["texture_bytes"] += e.x
        elif k == "wait":
            stats["busy_waits"] += e.z
        elif k == "process_kib":
            self.memory.append((e.x, e.y, e.z))
        elif k == "stream_kib":
            stats["peak_stream"] = max(stats["peak_stream"], e.x)
            stats["end_queue_peak"] = max(stats["end_queue_peak"], e.z)
            stats["end_priority_peak"] = max(stats["end_priority_peak"], e.w)
            stats["over_budget"] += e.x > e.y > 0
            f["used"] = e.x
        elif k == "requests":
            stats["pending_repeats"] += e.y
            stats["resident_hits"] += e.z
        elif k == "visibility":
            require(0 <= e.w <= e.z <= e.y <= e.x, "invalid visibility counts")
            f["candidates"], f["near"], f["buildings"] = e.x, e.z, e.w
            stats["near_hits"] += e.z
            stats["building_hits"] += e.w
        elif k == "frame_end":
            f["world"] = int(e.x and not e.y and not e.z)
        elif k == "idle":
            require(e.frame and "candidates" in f and "used" in f, "missing frame summary")
            f["start"], f["id"], f["idle"], f["paused"] = e.us, e.frame, e.wall, e.z
            if self.frames:
                prev = self.frames[-1]
                prev["gap"] = e.us - prev["start"]
                require(prev["gap"] >= prev["idle"], "overlapping Idle intervals")
            self.frames.append(f)
            self.current = Counter()

    def load(self, path):
        rows = latest = 0
        end = None
        with open(path, newline="", encoding="utf-8-sig") as src:
            reader = csv.reader(src, strict=True)
            require(next(reader, None) == HEADER, "wrong CSV header")
            for row in reader:
                require(len(row) == len(HEADER), f"bad row {reader.line_num}")
                e = Event(int(row[0]), int(row[1]), row[2], *(int(n) for n in row[3:]))
                require(e.us >= 0 and e.frame >= 0 and e.gen >= 0 and 0 <= e.own <= e.wall,
                        f"invalid span at {reader.line_num}")
                if e.tag == "end":
                    end = e
                    break
                latest = max(latest, e.us + e.wall)
                if rows == 0:
                    require(e.tag == "format" and e.x == 1 and e.y == 2048 and e.z > 0 and e.w > 0,
                            "unsupported format")
                    self.fmt = e
                elif rows == 1:
                    require(e.tag == "layout" and 0 < e.x < e.y < e.z < e.w, "bad layout")
                    self.layout = e
                else:
                    require(e.tag not in ("format", "layout"), "duplicate header")
                    self.record(e)
                rows += 1
            if end is None:
                raise ValueError("INCOMPLETE: missing end")
            require(next(reader, None) is None and rows >= 2 and end.x == rows and latest <= end.us,
                    "INCOMPLETE: bad end/time/count")
        require(not end.y and rows < self.fmt.z, f"INCOMPLETE: buffer full or dropped rows={end.y}")
        require(end.frame == len(self.frames) > 0 and not self.current and
                all(self.count[k] == end.frame for k in ("stream_kib", "requests", "visibility")),
                "INCOMPLETE: missing frames")
        require(end.z == len(self.pending) and all(b.source and not b.io for b in self.pending.values()),
                "INCOMPLETE: ticket mismatch")
        require(end.w == self.count["memory_error"] and self.tier is None and not self.entries and not self.snapshot,
                "INCOMPLETE: memory or crossing mismatch")
        require(self.stats["main_self"] == self.wall["idle"], "main-thread exclusive time mismatch")
        if end.z:
            self.warnings.append(f"{end.z} in-flight batches excluded at stop")
        if end.w or not self.memory:
            self.warnings.append(f"memory sampling incomplete: errors={end.w}")
        if self.stats["io_errors"] or self.count["read_failure"] or self.stats["sync_failed"] or self.count["reject"]:
            self.warnings.append("read or sync failure; inspect before comparing")
        if self.stats["col_missing"] or self.stats["texture_errors"]:
            self.warnings.append("collision or native texture not ready")
        self.end = end

    def resources(self):
        kinds = {name: Counter() for name in KINDS}
        history, hot = {}, Counter()
        for life in self.life.values():
            r, ready = life.request, life.ready
            group = kinds[KINDS[sum(r.asset >= bound for bound in self.layout[7:10])]]
            group["new"] += 1
            if not ready:
                group["empty" if life.empty else "removed_unready" if life.removed else "unresolved"] += 1
                if life.binding:
                    group["read_unready_B"] += life.binding[2] * self.fmt.y
                continue
            group["ready"] += 1
            self.samples["request->ready"].append(ready.us - r.us)
            if life.removed:
                self.samples["residence"].append(life.removed.us - ready.us)
            if life.instance is not None:
                self.samples["ready->instance"].append(life.instance - ready.us)
            if life.draw is not None:
                self.samples["ready->draw"].append(life.draw - ready.us)
                self.samples["request->draw"].append(life.draw - r.us)
                group["drawn"] += 1
            if life.rejected or life.binding != (ready.z, ready.w, ready.y) or life.submitted > ready.us:
                group["unmatched"] += 1
                continue
            self.samples["request->submit"].append(life.submitted - r.us)
            size = ready.y * self.fmt.y
            key = (life.world, r.asset, life.binding)
            previous = history.get(key)
            history[key] = life
            if previous is None:
                bucket = "first"
            elif previous.removed and previous.removed.us <= r.us:
                bucket = "reload"
                gap = life.submitted - previous.removed.us
                self.samples["remove->resubmit"].append(gap)
                hot[r.asset] += size
                for sec in (2, 5):
                    if gap <= sec * 1_000_000:
                        group[f"reload_{sec}s_B"] += size
            else:
                group["unmatched"] += 1
                continue
            group[bucket] += 1
            group[bucket + "_B"] += size
            group[bucket + "_us"] += life.conversion
        total = sum(kinds.values(), Counter())
        if total["unmatched"]:
            self.warnings.append(f"{total['unmatched']} ready generations lack a complete matching read/release")
        return kinds, total, hot

    def windows(self, budget):
        frames = self.frames[:-1]
        for e, tier, snap, roles in self.crossings:
            print(f"cross #{e.frame} {LEVELS.get(e.x, e.x)}->{LEVELS.get(e.y, e.y)} {TIERS[tier]} "
                  f"wall={e.wall/1000:.3f}ms pending={e.z} priority={e.w} slots={snap.y} queue={dict(roles)}")
            if "performance" in self.settings:
                frame = self.frames[e.frame - 1]
                print(f"  deferred TXD={frame['island_tail']} DFF={frame['tail_parent']}")
            for seconds in (2, 5):
                left, right = e.us - seconds*1_000_000, e.us + seconds*1_000_000
                complete = self.frames[0]["start"] <= left and self.frames[-1]["start"] >= right
                group = [f for f in frames if left <= f["start"] < right or f["id"] == e.frame]
                print(f"  +/-{seconds}s {'full' if complete else 'PARTIAL'}: {pacing(group, budget)}")
                if not group:
                    continue
                peak = max(group, key=lambda f: f["gap"])
                print(f"    peak=#{peak['id']} sync_batches={sum(f['sync_batches'] for f in group)} "
                      f"sync_read_files={sum(f['sync_read_files'] for f in group)} "
                      f"stream_peak_KiB={max(f['used'] for f in group)} "
                      f"non_world_or_paused={sum(not f['world'] or f['paused'] for f in group)}")
                fields = [f"{k}={sum(f[k] for f in group)/1000:.3f}/{peak[k]/1000:.3f}"
                          for k in PHASES if any(k in f for f in group)]
                print("    wall_ms(window/peak, nested):", " ".join(fields) or "n/a")

    def report(self, fps):
        kinds, total, hot = self.resources()
        s, c, budget = self.stats, self.count, 1_000_000 / fps
        print(f"rows={self.end.x} idle={len(self.frames)} target={fps}Hz capture={self.end.us/1e6:.3f}s "
              f"buffer_MiB={self.fmt.z*self.fmt.w/2**20:.1f} dropped={self.end.y} in_flight={self.end.z}")
        if "performance" in self.settings:
            print("IslandPrefetch,ReclaimMode,StreamTime,FramePacing =", self.settings["performance"])
            print("DisplayTime,LightCubes,ScaleDebugMenu,CameraFixes =", self.settings.get("display_options"))
            print("shows (cap,vsync_request,menu,pacing_Hz):", dict(self.pacing_modes))
            print(f"tail TXD={c['island_tail']} DFF={c['tail_parent']} ready={c['tail_ready']} "
                  f"dropped={c['tail_drop']} near_hits={s['tail_near']} max_game_ms={s['tail_max_ms']} "
                  f"pending={len(self.tail)} interrupted={s['tail_interrupted']} unpaired={s['tail_unpaired']}")
            print(f"evict trials={c['evict_choice']} alternate={s['alternate']} no_victim={s['no_victim']} "
                  f"scanned={s['evict_scanned']}")
            print(f"rotation vehicle={s['vehicle_turns']}/{s['vehicle_ms']}ms "
                  f"ped={s['ped_turns']}/{s['ped_ms']}ms group_resets={c['zone_group']}")
            fades = self.samples["fade_game_ms"]
            print(f"fade starts={c['fade_start']} natural_full={c['fade_full']} "
                  f"game_ms_min_max={(min(fades), max(fades)) if fades else 'n/a'}")
        print("Idle start intervals (not GPU Present):", pacing(self.frames[:-1], budget))
        print("Idle CPU wall:", timings([f["idle"] for f in self.frames]),
              "non_world_or_paused=", sum(not f["world"] or f["paused"] for f in self.frames))
        print(f"peak_KiB stream={s['peak_stream']} over_budget_frames={s['over_budget']} "
              f"frame_end_queue_peak={s['end_queue_peak']} frame_end_priority_peak={s['end_priority_peak']} "
              f"process(working,private,lifetime_peak)={tuple(map(max, zip(*self.memory))) if self.memory else 'n/a'}")
        print(f"new={c['request']} pending_repeat={s['pending_repeats']} resident_hit={s['resident_hits']} "
              f"upgrade={c['upgrade']} near_hits={s['near_hits']} near_building_hits={s['building_hits']}")
        print(f"request_origins={dict(self.sources)} remove_origins={dict(self.reasons)}")
        print(f"batches={c['submit']} worker={s['worker']} observed={c['observed']} io_errors={s['io_errors']} "
              f"retries={s['retries']} rejected_submits={c['reject']} read_failures={c['read_failure']} "
              f"load_all_failed={s['sync_failed']} incomplete_conversions={s['rejected']} "
              f"sync_batches={s['sync_batches']} sync_read_files={s['sync_read_files']}")
        read_bytes = s["successful_sectors"] * self.fmt.y
        confirmed = total["first_B"] + total["reload_B"]
        print(f"successful_read_B={read_bytes} confirmed_B={confirmed} unmatched_or_unused_B={read_bytes-confirmed} "
              f"first_share={ratio(total['first_B'], confirmed)} reload_share={ratio(total['reload_B'], confirmed)} "
              f"reload_2s_share={ratio(total['reload_2s_B'], confirmed)} "
              f"reload_5s_share={ratio(total['reload_5s_B'], confirmed)} "
              f"main_wait_share={ratio(s['wait_self'], self.wall['idle'])} busy_waits={s['busy_waits']}")
        fields = ("new", "ready", "drawn", "empty", "removed_unready", "unresolved", "read_unready_B", "unmatched",
                  "first", "reload", "first_B", "reload_B", "reload_2s_B", "reload_5s_B", "first_us", "reload_us")
        print("type", *fields)
        for name, group in [*kinds.items(), ("ALL", total)]:
            if group["new"]:
                print(name, *(group[k] for k in fields))
        print("top reload B (id,bytes):", hot.most_common(8) or "n/a")
        for name in ("submit->io", "io", "io_end->observed", "request->submit", "request->ready",
                     "ready->instance", "ready->draw", "request->draw", "residence", "remove->resubmit"):
            print(name, timings(self.samples[name]))
        for name in ("txd_scan", "anim_scan", "select"):
            print(f"{name} calls={c[name]} nodes={s[name+'_nodes']} channel_slots={s[name+'_slots']} "
                  f"self_ms={self.own[name]/1000:.3f}")
        for name in ("peds", "cars"):
            if c[name]:
                print(f"{name} opportunities={c[name]} allowed={s[name+'_allowed']} forced={s[name+'_forced']} "
                      f"max_skip_counter={s[name+'_max_skip']} pre_count_max={s[name+'_max_count']}")
            else:
                print(name, "n/a")
        print(f"collision_waits={c['collision']} still_missing={s['col_missing']} script_sync={c['script_sync']} "
              f"texture_chunk_B={s['texture_bytes']} texture_failed={s['texture_errors']}")
        print("main phases (count wall_ms[nested] self_ms):")
        for name, _ in self.wall.most_common():
            print(f"  {name} {c[name]} {self.wall[name]/1000:.3f} {self.own[name]/1000:.3f}")
        if not self.crossings:
            print("island windows: n/a")
        self.windows(budget)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv")
    parser.add_argument("--fps", type=int, required=True, help="target frame rate, not a simulated time step")
    args = parser.parse_args()
    if args.fps <= 0:
        parser.error("--fps must be positive")
    capture = Capture()
    try:
        capture.load(args.csv)
        capture.report(args.fps)
    except (OSError, ValueError, csv.Error) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 2
    for warning in capture.warnings:
        print(f"WARNING: {warning}", file=sys.stderr)
    return int(bool(capture.warnings))


if __name__ == "__main__":
    sys.exit(main())
