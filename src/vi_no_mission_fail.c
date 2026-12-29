/* VI No Mission Fail for VODKA (GTA VI Xbox Series build 1.0.2.1, game_scarlett_master.exe).
   When the player character shoots or kills a friendly or neutral mission character, the mission's script is not told:
   the questions scripts ask about a character ("dead?", "health?", "how many of the list are alive?", "hurt by the
   player?") are answered as if he were fine. Enemies are reported truthfully, or 'kill everyone' steps would never end.
   Nothing else is changed: the character really dies.

   VODKA loads every .asi/.dll in its mods folder before it maps the game. A thread waits for the game image
   (TimeDateStamp 0x6AF783D4, SizeOfImage 0xB06D000), checks every byte it is going to change, and only then patches.

   How: a script question is a small native handler that calls one inner function and stores its answer. The 32-bit
   distance of that call is pointed at a function here, which calls the game's own one first and then may change the answer.
   Options: VI-NoMissionFail.ini beside the mod (not needed). Log: VI-NoMissionFail.log beside the mod.
   No C runtime: built with clang (x86_64-pc-windows-msvc) + lld-link against kernel32 only. */

typedef unsigned long long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef u64 SIZE_T;
typedef int BOOL;
typedef void *HANDLE;
typedef unsigned short WCHAR;
#ifdef TEST
#define ABI __attribute__((ms_abi))
#else
#define ABI
#endif
#define VERSION "1.3"

/* ---- game addresses (offsets in the image) ---- */
#define PED_RVA 0xAB56E38u         /* player ped pointer */
#define F_PED_OF_REF 0x526E340u    /* (ref *) -> ped or 0 */
#define F_RELATION 0x2145170u      /* (pedA, pedB) -> how A feels about B: 0-3 friendly to neutral, 4 dislike, 5 hate */
#define F_IN_COMBAT 0x50A0E20u     /* (ped, target) -> bool */
#define F_KILLER 0x14FC240u        /* (id, bool) -> entity that did the (final / most) damage */
#define F_KILLER2 0x37FFA10u       /* (ped, u32 *weapon) -> entity */
#define F_PED_DEAD 0x4E23920u      /* (id) -> bool */
#define F_KNOCKED_OUT 0x3CE1050u   /* (ped) -> bool, IS_PED_INCAPACITATED */
#define F_KO2 0x437440u            /* (ped) -> bool, WAS_PED_KNOCKED_OUT */
#define F_DYING 0x4EB1320u         /* (id) -> bool: bleeding out, before he is dead */
#define F_FATAL 0x437460u          /* (ped) -> bool, IS_PED_FATALLY_INJURED: dead or bleeding out */
#define F_STORY_REC 0x445600u      /* (story character ref *) -> record or 0 */
#define F_STORY_HASH 0x5168730u    /* (name hash) -> record or 0 */
#define F_STORY_PED 0x4FDEC90u     /* (*(record + 0x38)) -> ped or 0 */
#define STORY_TAB 0xA9EC8E8u       /* table F_STORY_HASH looks in; empty while the game starts */
#define STORY_MGR 0xA94B7A8u       /* -> +0x138 name hash of the partner */
#define F_ENT_DEAD 0x437550u       /* (ped) -> bool, IS_ENTITY_DEAD */

typedef struct { u64 a, b; } REF;
typedef struct {
    volatile u32 id;
    u8 state, why, fought, hurt, known, relp, rel, origin;   /* state: 0 not decided, 1 hidden from scripts, 2 told to scripts */
    u32 checked, downat, lied; int health; u8 ko, partner; REF ref;
} CH;
#define NCH 1024
#define NLINE 512
static CH ch[NCH];
static CH *hid[64]; static volatile u32 nhid;
typedef struct { volatile u32 ready; u32 t, id; int health; u8 state, why, fought, hurt, rel, relp, origin, q, k1, k2, k3, known, ko, partner; } LINE;
static LINE line[NLINE]; static volatile u32 nline;
static u64 g_base, g_real[32];
static volatile u32 g_now, g_hidtime, g_lies[32], g_asks[32];
static int g_on = 1, g_any, g_hurt = 1;

static u32 since(u32 t) { int d = (int)(g_now - t); return d < 0 ? 0 : (u32)d; }
#define CALL(ret, rva, ...) ((ABI ret (*)(__VA_ARGS__))(g_base + (rva)))

static u64 ped_of(const REF *r) { REF t = *r; return t.a ? CALL(u64, F_PED_OF_REF, REF *)(&t) : 0; }
static u32 origin(u64 ped) { return *(u32 *)(ped + 0xE8) >> 18 & 15; }

/* any kind of 'out of action': dead, bleeding out or knocked out */
static int is_down(u64 ped) {
    u32 id = *(u32 *)(ped + 0x9C);
    return (CALL(u32, F_PED_DEAD, u32)(id) & 255) || (CALL(u32, F_DYING, u32)(id) & 255) || (CALL(u32, F_FATAL, u64)(ped) & 255) ||
           (CALL(u32, F_ENT_DEAD, u64)(ped) & 255) || (CALL(u32, F_KNOCKED_OUT, u64)(ped) & 255) || (CALL(u32, F_KO2, u64)(ped) & 255);
}

/* the ped of a story character's record, as _GET_PERSCHAR_PED_INDEX and _GET_PARTNER_PED find it */
static u64 story_ped(u64 rec) { return rec && *(u64 *)(rec + 0x38) ? CALL(u64, F_STORY_PED, u64)(*(u64 *)(rec + 0x38)) : 0; }
static u64 story_by_hash(u32 h) { return h && *(volatile u64 *)(g_base + STORY_TAB) ? CALL(u64, F_STORY_HASH, u32)(h) : 0; }
static volatile u64 g_partner; static volatile u32 g_partner_t;
static int is_partner(u64 ped) {
    if (!g_partner_t || since(g_partner_t) > 100) {
        u64 m = *(volatile u64 *)(g_base + STORY_MGR); u32 h = m ? *(u32 *)(m + 0x138) : 0;
        g_partner = story_ped(story_by_hash(h)); g_partner_t = g_now | 1;
    }
    return ped == g_partner;
}
/* the memory of one mission character or the partner; 0 for anyone else (street people, police, the player).
   Someone who is already known stays known: a mission can let a character go (SET_PED_AS_NO_LONGER_NEEDED), which makes him an
   ordinary person for the game, and still ask whether he is dead in the same frame. */
static CH *get(u64 ped) {
    if (!ped || *(u8 *)(ped + 0x30) != 3 || ped == *(volatile u64 *)(g_base + PED_RVA)) return 0;
    u32 o = origin(ped), id = *(u32 *)(ped + 0x9C); int partner = is_partner(ped);
    if (!id) return 0;
    int mission = o == 6 || o == 7 || partner;
    u32 h = (id * 0x9E3779B1u) >> 22; CH *old = 0;
    for (u32 i = 0; i < 16; i++) {
        CH *c = &ch[(h + i) & (NCH - 1)];
        if (c->id == id) { c->partner = (u8)partner; return c; }
        if (!c->id) { old = c; break; }
        if (c->state != 1 && (!old || c->checked < old->checked)) old = c;
    }
    if (!old || !mission) return 0;
    u8 *p = (u8 *)old; for (u32 i = 0; i < sizeof *old; i++) ((volatile u8 *)p)[i] = 0;
    old->origin = (u8)o; old->rel = old->relp = 255; old->partner = (u8)partner; old->id = id;
    return old;
}
static int hates(u32 r) { return r == 4 || r == 5; }
static int enemy(const CH *c) { return !c->partner && (c->fought || hates(c->rel) || hates(c->relp)); }

static void feel(CH *c, u64 ped, u64 pl) { c->rel = (u8)CALL(u32, F_RELATION, u64, u64)(ped, pl); c->relp = (u8)CALL(u32, F_RELATION, u64, u64)(pl, ped); }
/* he is up: remember how he stands to the player, until the player has hurt him (after that he may well be angry) */
static void up(CH *c, u64 ped) {
    u64 pl = *(volatile u64 *)(g_base + PED_RVA);
    if (!pl) return;
    c->checked = g_now;
    if (c->state) { c->state = 0; c->downat = 0; }           /* he got up again */
    if (!c->hurt && CALL(u64, F_KILLER, u32, u32)(c->id, 1) == pl) c->hurt = 1;
    if (c->hurt && c->known) return;
    feel(c, ped, pl);
    if (!c->hurt && (CALL(u32, F_IN_COMBAT, u64, u64)(ped, pl) & 255)) c->fought = 1;
    c->known = 1;
}
/* he is down (dead or knocked out): 1 = keep it from the script */
static int down(CH *c, u64 ped, const REF *r, u32 q, int byplayer) {
    if (c->state == 2 && c->why == 1 && c->ko && since(c->checked) > 500) {   /* knocked out by someone else, then shot by the player? */
        c->checked = g_now;
        if (CALL(u64, F_KILLER, u32, u32)(c->id, 1) != *(volatile u64 *)(g_base + PED_RVA)) return 0;
        c->state = 0;
    }
    if (c->state == 2 && c->why == 1 && byplayer) c->state = 0;
    if (c->state) return c->state == 1;
    u64 pl = *(volatile u64 *)(g_base + PED_RVA); u32 wp = 0;
    if (!pl) return 0;
    if (!c->known) feel(c, ped, pl);
    if (!c->downat) c->downat = g_now | 1;
    u64 k1 = CALL(u64, F_KILLER, u32, u32)(c->id, 0), k2 = CALL(u64, F_KILLER, u32, u32)(c->id, 1), k3 = CALL(u64, F_KILLER2, u64, u32 *)(ped, &wp);
    int mine = byplayer || k1 == pl || k2 == pl || k3 == pl;
    if (!mine && !g_any) {
        if (!k1 && !k2 && !k3 && !enemy(c) && since(c->downat) < 400) return 1;   /* the game has not noted who did it yet */
        c->why = 1; c->state = 2;
    } else if (enemy(c)) { c->why = 2; c->state = 2; }
    else {
        c->why = 0; c->state = 1; g_hidtime = g_now | 1;
        u32 n = __sync_fetch_and_add(&nhid, 1); hid[n & 63] = c;
    }
    c->ko = !(CALL(u32, F_PED_DEAD, u32)(c->id) & 255);
    u32 n = __sync_fetch_and_add(&nline, 1);
    if (n < NLINE) {
        LINE *l = &line[n];
        l->t = g_now; l->id = c->id; l->health = c->health; l->state = c->state; l->why = c->why; l->fought = c->fought;
        l->hurt = c->hurt; l->rel = c->rel; l->relp = c->relp; l->origin = c->origin; l->q = (u8)q; l->known = c->known; l->ko = c->ko; l->partner = c->partner;
#define WHO(k) ((u8)(!(k) ? 0 : (k) == pl ? 1 : (k) == ped ? 2 : *(u8 *)((k) + 0x30) == 3 ? 3 : 4))
        l->k1 = WHO(k1); l->k2 = WHO(k2); l->k3 = WHO(k3);
        __sync_synchronize(); l->ready = 1;
    }
    return c->state == 1;
}
/* a character that is gone (body removed) but was hidden */
static int gone(const REF *r) {
    u32 n = nhid; if (n > 64) n = 64;
    if (r->a) for (u32 i = 0; i < n; i++) if (hid[i] && hid[i]->state == 1 && hid[i]->ref.a == r->a && hid[i]->ref.b == r->b) return 1;
    return 0;
}
/* isdown = the game's true answer; returns 1 when the script must hear 'he is fine' */
static int judge(const REF *r, u64 ped, int isdown, u32 q) {
    g_asks[q]++;
    if (!ped) return isdown && r && gone(r) ? (g_lies[q]++, 1) : 0;
    CH *c = get(ped);
    if (!c) return 0;
    if (r && c->ref.b != r->b) c->ref = *r;
    if (!isdown) {
        if (since(c->checked) < 200) return 0;
        if (!is_down(ped)) up(c, ped);
        return 0;
    }
    if (!down(c, ped, r, q, 0)) return 0;
    c->lied++; g_lies[q]++;
    return 1;
}

/* ---- the script questions ---- */
typedef ABI u32 (*Q1)(REF *);
typedef ABI u32 (*Q3)(REF *, u32, u32);
#define YESNO(name, q) static ABI u32 name(REF *r) { REF k = *r; u32 v = ((Q1)g_real[q])(r) & 255; return judge(&k, ped_of(&k), v != 0, q) ? 0 : v; }
YESNO(q_entity_dead, 0) YESNO(q_dead_or_dying, 1) YESNO(q_fatally_injured, 2) YESNO(q_dying, 3)
static ABI u32 q_active(REF *r, u32 flags, u32 x) {
    REF k = *r; u32 v = ((Q3)g_real[4])(r, flags, x) & 255; u64 ped = ped_of(&k);
    int d = !v && (!ped || is_down(ped));
    return judge(&k, ped, d, 4) ? 1 : v;
}
static ABI int q_health(REF *r) {
    REF k = *r; int v = ((ABI int (*)(REF *))g_real[5])(r); u64 ped = ped_of(&k); CH *c;
    if (!ped && v > 0) return v;                             /* a car or an object */
    if (judge(&k, ped, v <= 0, 5)) { c = ped ? get(ped) : 0; return c && c->health > 0 ? c->health : 100; }
    if (ped && v > 0 && (c = get(ped)) != 0 && !c->hurt) c->health = v;
    return v;
}
/* one entry of a mission's list: alive (and, when asked, not knocked out)? */
static ABI u32 q_list(REF *r, u32 flags, u32 ko) {
    REF k = *r; u32 v = ((Q3)g_real[6])(r, flags, ko) & 255; u64 ped = ped_of(&k);
    int d = !v && (!ped || is_down(ped));
    return judge(&k, ped, d, 6) ? 1 : v;
}
static ABI u32 q_knocked_out2(u64 ped) { u32 v = ((ABI u32 (*)(u64))g_real[19])(ped) & 255; return ped && judge(0, ped, v != 0, 19) ? 0 : v; }
static ABI u32 q_knocked_out3(u64 ped, u32 a, u32 b) { u32 v = ((ABI u32 (*)(u64, u32, u32))g_real[20])(ped, a, b) & 255; return ped && judge(0, ped, v != 0, 20) ? 0 : v; }
static ABI u32 q_knocked_out(u64 ped) { u32 v = ((ABI u32 (*)(u64))g_real[7])(ped) & 255; return ped && judge(0, ped, v != 0, 7) ? 0 : v; }

/* story characters by name: a question that changes to 'dead' just after a hidden kill keeps its old answer */
static struct { REF r; u32 no; u8 hold, k; } sc[128]; static volatile u32 nsc;
static u32 story(REF k, u32 v, u32 q, u64 rec) {
    if (v) { u64 ped = story_ped(rec); if (ped && get(ped) && is_down(ped)) return judge(0, ped, 1, q) ? 0 : v; }
    g_asks[q]++;
    u32 n = nsc > 128 ? 128 : nsc, i;
    for (i = 0; i < n; i++) if (sc[i].k == q && sc[i].r.a == k.a && sc[i].r.b == k.b) break;
    if (i == n) { if (v) return v; i = __sync_fetch_and_add(&nsc, 1) & 127; sc[i].r = k; sc[i].k = (u8)q; sc[i].hold = 0; }
    if (!v) { sc[i].no = g_now | 1; sc[i].hold = 0; return 0; }
    if (!sc[i].hold && g_hidtime && since(g_hidtime) < 10000 && since(sc[i].no) < 12000) sc[i].hold = 1;
    if (!sc[i].hold) return v;
    g_lies[q]++; return 0;
}
static ABI u32 q_story_dead(REF *r) { REF k = *r; u32 v = ((Q1)g_real[8])(r) & 255; REF t = k; return story(k, v, 8, v ? CALL(u64, F_STORY_REC, REF *)(&t) : 0); }
static ABI u32 q_story_alive(u32 who) { REF k = { who, 1 }; u32 v = !(((ABI u32 (*)(u32))g_real[17])(who) & 255); return !story(k, v, 17, v ? story_by_hash(who) : 0); }
static ABI u32 q_story_gone_hash(u32 h) { REF k = { h, 0 }; u32 v = ((ABI u32 (*)(u32))g_real[18])(h) & 255; return story(k, v, 18, v ? story_by_hash(h) : 0); }
static ABI u32 q_story_gone(REF *r) { REF k = *r; u32 v = ((Q1)g_real[9])(r) & 255; REF t = k; return story(k, v, 9, v ? CALL(u64, F_STORY_REC, REF *)(&t) : 0); }

/* 'was he hurt (by the player)?' */
static u32 hurtq(u64 ped, u64 by, int anyone, u32 v, u32 q) {
    g_asks[q]++;
    if (!v || !g_hurt || !ped) return v;
    u64 pl = *(volatile u64 *)(g_base + PED_RVA); CH *c = get(ped);
    if (!c || !pl) return v;
    if (anyone ? CALL(u64, F_KILLER, u32, u32)(c->id, 1) != pl : by != pl) return v;
    if (!c->known && !c->state) { if (is_down(ped)) feel(c, ped, pl); else up(c, ped); }
    if (c->state == 2 || enemy(c)) return v;
    g_lies[q]++; return 0;
}
static ABI u32 h_by_entity(REF *r, REF *by, u32 a, u32 b) {
    REF k = *r, m = *by; u32 v = ((ABI u32 (*)(REF *, REF *, u32, u32))g_real[10])(r, by, a, b) & 255;
    return hurtq(ped_of(&k), ped_of(&m), 0, v, 10);
}
static ABI u32 h_any_ped(REF *r) { REF k = *r; u32 v = ((Q1)g_real[11])(r) & 255; return hurtq(ped_of(&k), 0, 1, v, 11); }
static ABI u32 h_any_entity(REF *r) { REF k = *r; u32 v = ((Q1)g_real[12])(r) & 255; return hurtq(ped_of(&k), 0, 1, v, 12); }
static ABI u32 h_any_type(REF *r, u32 a, u32 b) { REF k = *r; u32 v = ((Q3)g_real[13])(r, a, b) & 255; return hurtq(ped_of(&k), 0, 1, v, 13); }
static ABI u32 h_recently(u64 e, u64 by, u32 a, float t) { return hurtq(e, by, 0, ((ABI u32 (*)(u64, u64, u32, float))g_real[14])(e, by, a, t) & 255, 14); }
static ABI u32 h_kind(REF *r, REF *by, u32 a, u32 b, u32 c, u32 d) {
    REF k = *r, m = *by; u32 v = ((ABI u32 (*)(REF *, REF *, u32, u32, u32, u32))g_real[15])(r, by, a, b, c, d) & 255;
    return hurtq(ped_of(&k), ped_of(&m), 0, v, 15);
}

/* 'who, when and how was he killed?' - a hidden character has no killer, no cause and no time of death */
static int no_death(u64 ped, u32 q) { return ped && get(ped) && is_down(ped) && judge(0, ped, 1, q); }
static ABI u32 h_last_by(REF *r, REF *by, u32 a, u32 b) {
    REF k = *r, m = *by; u32 v = ((ABI u32 (*)(REF *, REF *, u32, u32))g_real[21])(r, by, a, b) & 255;
    return hurtq(ped_of(&k), ped_of(&m), 0, v, 21);
}
static ABI u32 h_any_vehicle(REF *r) { REF k = *r; u32 v = ((Q1)g_real[29])(r) & 255; return hurtq(ped_of(&k), 0, 1, v, 29); }
static ABI REF *k_killer(REF *out, u64 ent, u64 x) {
    REF *o = ((ABI REF *(*)(REF *, u64, u64))g_real[22])(out, ent, x);
    if (ent && no_death(ent, 22)) out->a = out->b = 0;
    return o;
}
static ABI REF *k_source(REF *out, REF *r) {
    REF k = *r, *o = ((ABI REF *(*)(REF *, REF *))g_real[23])(out, r);
    if (no_death(ped_of(&k), 23)) out->a = out->b = 0;
    return o;
}
static ABI u32 k_cause(REF *r) { REF k = *r; u32 v = ((Q1)g_real[24])(r); return v && no_death(ped_of(&k), 24) ? 0 : v; }
static ABI u32 k_time(REF *r) { REF k = *r; u32 v = ((Q1)g_real[25])(r); return v && no_death(ped_of(&k), 25) ? 0 : v; }
static ABI u32 k_stealth(u64 ped) { u32 v = ((ABI u32 (*)(u64))g_real[26])(ped) & 255; return v && no_death(ped, 26) ? 0 : v; }
static ABI u32 k_takedown(u64 ped) { u32 v = ((ABI u32 (*)(u64))g_real[27])(ped) & 255; return v && no_death(ped, 27) ? 0 : v; }
static ABI u32 k_headshot(REF *r) { REF k = *r; u32 v = ((Q1)g_real[28])(r) & 255; return v && no_death(ped_of(&k), 28) ? 0 : v; }

/* ---- messages ----
   The game also tells scripts by itself: every script thread collects the messages of the types it registered (0xAEB720, group 0).
   A message: +0x10 type (index in the name table 0x6307790), +0x120 id of the victim, +0x124 id of who did it. The type is read
   by one small function there; for a message about a hidden character it answers 'no type', so no script picks it up. The
   message itself stays, and the game's own listeners have had it already. */
#define E_DAMAGED 0x113u   /* EVENT_ENTITY_DAMAGED */
#define E_DESTROYED 0x115u /* EVENT_ENTITY_DESTROYED */
#define E_HURT 0x2BAu      /* same contents as EVENT_ENTITY_DAMAGED, sent when a person did it */
#define F_POOLS 0xABBE7C0u
static u64 ped_of_id(u32 id) {   /* as the game does it in 0x26F4BD0 */
    if ((id >> 17 & 31) != 3 || (id & 0x1FFFF) == 0x1FFFF) return 0;
    u64 p = *(u64 *)(g_base + F_POOLS + 3 * 8);
    if (!p || !*(u64 *)p || !*(u64 *)(p + 0x28)) return 0;
    u32 g = (*(u32 **)(p + 0x28))[id & 0x1FFFF], m = *(u32 *)(p + 0x30);
    if ((g >> 17 & 0x3FF) != id >> 22 || (g & m) != m) return 0;
    return *(u64 *)p + (u64)*(u32 *)(p + 8) * (id & 0x1FFFF);
}
static ABI u32 message(u64 e, u32 group) {
    u32 type = ((ABI u32 (*)(u64, u32))g_real[16])(e, group);
    if (type != E_DAMAGED && type != E_DESTROYED && type != E_HURT) return type;
    g_asks[16]++;
    u64 ped = ped_of_id(*(u32 *)(e + 0x120)), pl = *(volatile u64 *)(g_base + PED_RVA); CH *c = get(ped);
    if (!c || !pl) return type;
    int mine = *(u32 *)(e + 0x124) == *(u32 *)(pl + 0x9C), hide;
    if (type == E_DESTROYED) hide = down(c, ped, 0, 16, mine) && c->state == 1;
    else {
        if (!c->known && !c->state) { if (is_down(ped)) feel(c, ped, pl); else up(c, ped); }
        hide = c->state == 1 || (mine && g_hurt && c->state != 2 && !enemy(c));
    }
    if (!hide) return type;
    g_lies[16]++;
    return 0xFFFFFFFFu;
}

typedef struct { u32 at, real; const void *fn; u8 q, hurt; const char *name; } SITE;
static const SITE SITES[] = {
    { 0x3C0DDDE, 0x2084330, q_entity_dead, 0, 0, "IS_ENTITY_DEAD" },
    { 0x4BD005E, 0x2144F30, q_dead_or_dying, 1, 0, "IS_PED_DEAD_OR_DYING" },
    { 0x4BD05AE, 0x2144E00, q_fatally_injured, 2, 0, "IS_PED_FATALLY_INJURED" },
    { 0x4BD022E, 0x2144EC0, q_dying, 3, 0, "IS_PED_DYING" },
    { 0x4BCFBE1, 0x437210, q_active, 4, 0, "IS_PED_ACTIVE" },
    { 0x3C09F7E, 0x5DAB190, q_health, 5, 0, "GET_ENTITY_HEALTH" },
    { 0x447127F, 0x4471370, q_list, 6, 0, "list alive" },
    { 0x4475DC3, 0x4471370, q_list, 6, 0, "list knocked out" },
    { 0x3CD4774, 0x3CE1050, q_knocked_out, 7, 0, "IS_PED_INCAPACITATED" },
    { 0x4BDCEA4, 0x437440, q_knocked_out2, 19, 0, "WAS_PED_KNOCKED_OUT" },
    { 0x4BCF8C7, 0x4BE8120, q_knocked_out3, 20, 0, "_IS_INCAPACITATED" },
    { 0x4BD1E3E, 0x5E8F070, q_story_dead, 8, 0, "story character dead" },
    { 0x4BD1F5E, 0x4BE6D00, q_story_gone, 9, 0, "story character dead for good" },
    { 0x4BCF353, 0x4BE84C0, q_story_alive, 17, 0, "story character alive" },
    { 0x4BD1EF3, 0x4BE6D40, q_story_gone_hash, 18, 0, "story character dead for good (by name)" },
    { 0xAEB79F, 0x55B3CC0, message, 16, 0, "messages" },
    { 0x3C0D1EC, 0x20844C0, h_by_entity, 10, 1, "hurt by entity" },
    { 0x3C0D07E, 0x3C2D7D0, h_any_ped, 11, 1, "hurt by any ped" },
    { 0x3C0CF4E, 0x3C2D8F0, h_any_entity, 12, 1, "hurt by anything" },
    { 0x3C0D015, 0x3C2D830, h_any_type, 13, 1, "hurt by a type" },
    { 0x4BCED5D, 0x4BE8A80, h_recently, 14, 1, "hurt recently" },
    { 0x3C0D16C, 0x3C2D5B0, h_kind, 15, 1, "hurt by a kind of damage" },
    { 0x3C0E22C, 0x2083F10, h_last_by, 21, 1, "last hurt by entity" },
    { 0x3C0D0DE, 0x3C2D780, h_any_vehicle, 29, 1, "hurt by any vehicle" },
    { 0x4BCD095, 0x4BE97F0, k_killer, 22, 0, "killer" },
    { 0x4BCD897, 0x4BE9540, k_source, 23, 0, "source of death" },
    { 0x4BCC11E, 0x4BEA1B0, k_cause, 24, 0, "cause of death" },
    { 0x4BCD9EE, 0x4BE9500, k_time, 25, 0, "time of death" },
    { 0x4BDCDA4, 0x4BDD8A0, k_stealth, 26, 0, "killed by stealth" },
    { 0x4BDCE24, 0x4BDD870, k_takedown, 27, 0, "killed by takedown" },
    { 0x4BD338E, 0x4BE60B0, k_headshot, 28, 0, "killed by headshot" },
};
#define NS (sizeof SITES / sizeof SITES[0])

#ifndef TEST
#include "win.h"
#endif
