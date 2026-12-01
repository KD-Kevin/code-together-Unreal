const type = "code-together.unreal.scene-guide";
const validId = value => typeof value === "string" && /^[a-f0-9]{32}$/.test(value);
const validScene = value => typeof value === "string" && /^\/Unreal\/[a-f0-9]{32}$/.test(value);

class SceneGuides {
    constructor(send, memberRole) {
        this.send = send;
        this.memberRole = memberRole;
        this.rooms = new Map();
        this.members = new Map();
        this.lastPing = new WeakMap();
        this.sceneSnapshots = new Map();
        this.poses = new Map();
    }

    handle(client, { route, data }) {
        if (route !== "server" || client.presence.ownerApp !== "unreal" || client.user.participantKind !== "human" || !data) return;
        const { scene, state, removed, added } = data;
        if (state === "location" && scene === "") {
            this.remove(client);
            return;
        }
        if (!validScene(scene)) return;
        let room = this.rooms.get(scene);
        if (state === "location") {
            const previous = this.members.get(client)?.scene;
            if (previous && previous !== scene) this.removePose(client, previous);
            const map = typeof data.map === "string" ? data.map.trim().slice(0, 80) : "";
            const mode = this.members.get(client)?.mode ?? "discrete";
            this.members.set(client, { scene, map, mode, page: room?.guides.keys() ?? [][Symbol.iterator]() });
            this.reply(client, { scene, state: "replay" });
            this.publishActivity();
            if (previous && previous !== scene) this.publishSync(previous);
            this.publishSync(scene);
            for (const [peer, pose] of this.poses)
                if (peer.user !== client.user && pose.scene === scene) this.reply(client, pose);
            const snapshot = this.sceneSnapshots.get(scene);
            if (previous !== scene && snapshot?.revision === 0 && snapshot.authority && snapshot.authority !== client)
                this.reply(snapshot.authority, { scene, state: "sync.seed" });
            return;
        }
        const member = this.members.get(client);
        if (!member) return;
        if (member.scene === scene && state === "sync.mode") {
            if (["active", "discrete", "join", "off"].includes(data.mode)) {
                member.mode = data.mode;
                this.publishSync(scene);
            }
            return;
        }
        if (member.scene === scene && state === "pose") {
            const previous = this.poses.get(client);
            if (Date.now() - (previous?.time ?? 0) < 40 || !Array.isArray(data.transform) || data.transform.length !== 6 ||
                !data.transform.every((value, index) => Number.isFinite(value) && Math.abs(value) <= (index < 3 ? 1e9 : 360))) return;
            const pose = { scene, state, transform: data.transform, userId: client.user.userId, clientId: client.id,
                color: client.user.color, time: Date.now() };
            this.poses.set(client, pose);
            this.sendPose(client, pose);
            return;
        }
        if (member.scene === scene && state === "pose.clear") {
            this.removePose(client, scene);
            return;
        }
        if (member.scene === scene && typeof state === "string" && state.startsWith("sync.")) {
            this.sync(client, scene, state, data);
            return;
        }
        if (state === "ping" && member.scene === scene) {
            const { x, y, z } = data;
            const now = Date.now();
            if (now - (this.lastPing.get(client) ?? 0) < 250 || ![x, y, z].every(value => Number.isFinite(value) && Math.abs(value) <= 1e9)) return;
            this.lastPing.set(client, now);
            for (const [peer, target] of this.members) {
                if (peer !== client && target.scene === scene)
                    this.reply(peer, { scene, state, x, y, z, userId: client.user.userId, color: client.user.color });
            }
            return;
        }
        if (state === "next" && member.scene === scene && member.page) {
            for (let count = 0; count < 4; ++count) {
                const next = member.page.next();
                if (next.done) {
                    member.page = null;
                    this.reply(client, { scene, state: "done" });
                    return;
                }
                const guide = room?.guides.get(next.value);
                if (guide) this.reply(client, { scene, state: "edit", removed: [], added: [this.present(guide)] });
            }
            this.reply(client, { scene, state: "more" });
            return;
        }
        if (state !== "edit" || !Array.isArray(removed) || !Array.isArray(added) || removed.length > 512 || added.length > 512) return;
        if (!room && (member.scene !== scene || this.rooms.size >= 64)) return;
        room ??= { guides: new Map(), owners: new Map(), bytes: 0 };
        const ids = new Set();
        let bytes = room.bytes;
        let count = room.guides.size;
        let newIds = 0;
        let transferBytes = 0;
        for (const id of removed) {
            if (!validId(id) || ids.has(id)) return;
            if (room.owners.get(id) !== client.user) {
                this.reply(client, { scene, state: "rejected", reason: "That guide belongs to another participant or is no longer available." });
                return;
            }
            ids.add(id);
            const previous = room.guides.get(id);
            if (previous) {
                --count;
                bytes -= previous.points.length;
            }
        }
        for (const entry of added) {
            const { id, points } = entry ?? {};
            const owner = room.owners.get(id);
            if (!validId(id) || ids.has(id) || (owner && owner !== client.user) || (!owner && member.scene !== scene) ||
                typeof points !== "string" || points.length > 32768 || !/^[A-Za-z0-9+/]+={0,2}$/.test(points)) return;
            const decoded = Buffer.from(points, "base64");
            if (decoded.length < 24 || decoded.length > 24576 || decoded.length % 12 !== 0) return;
            for (let i = 0; i < decoded.length; i += 4) {
                const coordinate = decoded.readFloatLE(i);
                if (!Number.isFinite(coordinate) || Math.abs(coordinate) > 1e9) return;
            }
            ids.add(id);
            if (!owner) ++newIds;
            const previous = room.guides.get(id);
            if (!previous) ++count;
            bytes += points.length - (previous?.points.length ?? 0);
            transferBytes += points.length;
        }
        // Keep a gesture small enough for both the WebSocket and coordinator frames.
        if (count > 512 || bytes > 512 * 1024 || room.owners.size + newIds > 8192 || transferBytes > 512 * 1024) {
            this.reply(client, { scene, state: "rejected", reason: "The session guide limit was reached." });
            return;
        }
        this.rooms.set(scene, room);
        room.bytes = bytes;
        for (const id of removed) room.guides.delete(id);
        const published = [];
        for (const { id, points } of added) {
            const guide = { id, points, user: client.user };
            room.owners.set(id, client.user);
            room.guides.set(id, guide);
            published.push(this.present(guide));
        }
        for (const [peer, target] of this.members) {
            if (peer !== client && target.scene === scene) this.reply(peer, { scene, state: "edit", removed, added: published });
        }
    }

    present({ id, points, user }) {
        return { id, points, userId: user.userId, color: user.color };
    }

    reply(client, data) {
        this.send(client.socket, { type, route: "target", data });
    }

    remove(client) {
        const scene = this.members.get(client)?.scene;
        this.removePose(client, scene);
        if (this.members.delete(client)) {
            this.publishActivity();
            this.publishSync(scene);
        }
    }

    sendPose(source, pose) {
        for (const [peer, member] of this.members)
            if (peer.user !== source.user && member.scene === pose.scene) this.reply(peer, pose);
    }

    removePose(client, scene) {
        if (this.poses.delete(client))
            this.sendPose(client, { scene, state: "pose.clear", userId: client.user.userId, clientId: client.id });
    }

    publishSync(scene) {
        const peers = [...this.members].filter(([, member]) => member.scene === scene).map(([client]) => client);
        if (!peers.length && !this.sceneSnapshots.get(scene)?.revision) {
            this.sceneSnapshots.delete(scene);
            return;
        }
        const snapshot = this.sceneSnapshots.get(scene) ?? { revision: 0, authority: null };
        const eligible = peers.filter(client => this.members.get(client).mode !== "off");
        const owner = eligible.find(client => this.memberRole?.(client) === "owner");
        if (!eligible.includes(snapshot.authority))
            snapshot.authority = owner ?? eligible[0] ?? null;
        else if (snapshot.revision === 0 && owner)
            snapshot.authority = owner;
        if (peers.length && (this.sceneSnapshots.has(scene) || this.sceneSnapshots.size < 32))
            this.sceneSnapshots.set(scene, snapshot);
        for (const peer of peers)
            this.reply(peer, { scene, state: "sync.status", revision: snapshot.revision, authority: this.sceneSnapshots.has(scene) && peer === snapshot.authority,
                authorityUser: snapshot.authority?.user.userId ?? 0 });
    }

    sync(client, scene, state, data) {
        const snapshot = this.sceneSnapshots.get(scene);
        if (this.members.get(client).mode === "off") return;
        if (state === "sync.pull") {
            if (snapshot?.revision)
                this.reply(client, { scene, state: "sync.snapshot", revision: snapshot.revision, actors: snapshot.actors, removed: snapshot.removed });
            return;
        }
        if (state !== "sync.publish") return;
        const reject = reason => this.reply(client, { scene, state: "sync.rejected", reason });
        if (!snapshot || snapshot.authority !== client) { reject("Only the scene authority can publish a revision."); return; }
        if (data.revision !== snapshot.revision) { reject("The scene revision changed. Try syncing again."); return; }
        if (!Array.isArray(data.actors) || data.actors.length > 1024) { reject("Send at most 1024 actor transforms."); return; }
        if (Date.now() - (snapshot.publishedAt ?? 0) < 500) { reject("Wait for the current scene revision to publish."); return; }
        const ids = new Set();
        if (data.present !== undefined && (!Array.isArray(data.present) || data.present.length > 4096 || !data.present.every(validId))) {
            reject("The scene update contains invalid actor IDs.");
            return;
        }
        const present = new Set(data.present ?? []);
        const actors = [];
        for (const entry of data.actors) {
            const { id, transform, label, hidden, mesh } = entry ?? {};
            if (!validId(id) || ids.has(id) || !Array.isArray(transform) || transform.length !== 9 ||
                !transform.every((value, index) => Number.isFinite(value) && Math.abs(value) <= (index < 3 ? 1e9 : index < 6 ? 360 : 10000)) ||
                (label !== undefined && (typeof label !== "string" || label.length > 240)) ||
                (hidden !== undefined && typeof hidden !== "boolean") ||
                (mesh !== undefined && (typeof mesh !== "string" || mesh.length > 300 || !/^\/[\w/]+[.]\w+$/.test(mesh)))) {
                reject("The scene update contains an invalid actor transform.");
                return;
            }
            ids.add(id);
            present.add(id);
            actors.push({ id, transform, label, hidden, mesh });
        }
        const removed = new Set(snapshot.removed ?? []);
        for (const id of present) removed.delete(id);
        if (data.present !== undefined)
            for (const actor of snapshot.actors ?? [])
                if (actor.mesh && !present.has(actor.id)) removed.add(actor.id);
        if (removed.size > 4096) { reject("The scene deletion history is full."); return; }
        snapshot.revision++;
        snapshot.publishedAt = Date.now();
        snapshot.actors = actors;
        snapshot.removed = [...removed];
        this.publishSync(scene);
    }

    publishActivity() {
        const activity = Array.from(this.members, ([client, { scene, map }]) => ({ userId: client.user.userId, scene, map }));
        for (const client of this.members.keys())
            this.reply(client, { state: "activity", activity });
    }
}

module.exports = { SceneGuides, type };
