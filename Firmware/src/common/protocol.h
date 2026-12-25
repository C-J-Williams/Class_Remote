// Class Quiz - every ESP-NOW message sent between the master and the remotes.
//
// Rules
// - Every message starts with a Header (magic, version, type, remoteId, seq).
// - If you change any struct below, add 1 to PROTOCOL_VERSION. Boards with a
//   different version ignore each other, so flash every board after a change.
// - Add a new message by: adding a MsgType, adding a struct that starts with
//   `Header hdr;`, and adding a static_assert for its size at the bottom.
//
// How messages travel
// - ESP-NOW only allows 20 peers, and a class has ~30 remotes, so the MASTER
//   BROADCASTS everything. Each remote keeps only messages whose remoteId is its
//   own ID or ID_ALL.
// - Remotes send to the master's MAC (learned from ASSIGN_ID), so their messages
//   get ESP-NOW's automatic acknowledge and retry.
// - Everything stays on one fixed Wi-Fi channel. Never join a Wi-Fi network in
//   class mode: that moves the radio to the router's channel.

#pragma once
#include <stdint.h>

namespace proto {

constexpr uint8_t PROTOCOL_MAGIC   = 0xC9;  // "this is a Class Quiz packet"
constexpr uint8_t PROTOCOL_VERSION = 20;  // 20: send the class to Help (ScreenId::HELP)
constexpr uint8_t ESPNOW_CHANNEL   = 1;     // same on every board

// remoteId values
constexpr uint8_t ID_NONE     = 0;     // remote has not been given an ID yet
constexpr uint8_t ID_ALL      = 0xFF;  // master -> every remote
constexpr uint8_t MAX_REMOTES = 40;    // IDs 1..MAX_REMOTES

enum class MsgType : uint8_t {
  HELLO      = 1,  // remote -> broadcast: "I'm here, please give me an ID"
  ASSIGN_ID  = 2,  // master -> broadcast: "the remote with this MAC is ID n"
  PING       = 3,  // master -> remotes:   "are you there?"
  PONG       = 4,  // remote -> master:    reply to PING
  SET_COLOUR = 5,  // master -> remotes:   set the RGB LED
  SET_SCREEN = 6,  // master -> remotes:   "everyone go to this screen" (send to class)
  GROUPS     = 7,  // master -> remotes:   which colour group every remote is in
  PICK       = 8,  // master -> remotes:   random picker (spinning, then the result)
  SETTINGS   = 9,  // master -> remotes:   class-wide settings (SettingsMsg.flags)
  QUESTION   = 10, // master -> remotes:   the question on show and its stage
  ANSWER     = 11, // remote -> master:    "my answer is ..." (resent until acknowledged)
  ANSWER_ACK = 12, // master -> remote:    "got it" (or "too late")
  SCORES     = 13, // master -> remotes:   everyone's points (one packet for the class)
  LIGHT      = 14, // remote -> master:    "my traffic light is now ..."
  LIGHTS     = 15, // master -> remotes:   this round of traffic lights (a new one = cleared)
  HELP       = 16, // remote -> master:    "I'd like help" / "never mind"
  HELP_QUEUE = 17, // master -> remotes:   who is waiting for help, in order
  HELP_DONE  = 18, // master -> remote:    "the teacher is on the way" (or undone: back in line)
  GUESS      = 19, // remote -> master:    number guess: the number we dialled (resent)
  NAMES      = 20, // master -> remotes:   the class's names, in pages (count 0 = no class)
  CLAIM      = 21, // remote -> master:    "I'm this name" (NO_NAME = let it go)
  CLAIMS     = 22, // master -> remotes:   which remote has which name
  // Later: BUZZ ...
};

// Screens the master can send the class to (SetScreenMsg.screen).
enum class ScreenId : uint8_t {
  NONE = 0,
  DICE    = 1,  // param = index into the DICE list in dice.cpp
  PICKER  = 2,  // picker screen, "Get ready!" (clears an old result)
  WAITING = 3,  // "Please wait - eyes on the teacher" (talking / practice time)
  SCORES  = 4,  // top 3 podium; param 0 = remotes, 1 = groups
  TRAFFIC = 5,  // traffic light check-in: choose red / amber / green
  MENU    = 6,  // back to the remote's own main menu
  HELP    = 7,  // the Help screen ("I need help")
};

// Traffic light check-in (LightMsg.light, PongMsg.light)
enum Light : uint8_t { LIGHT_NONE = 0, LIGHT_RED = 1, LIGHT_AMBER = 2, LIGHT_GREEN = 3 };

// SettingsMsg.flags / PongMsg.flags
constexpr uint8_t FLAG_CALM = 0x01;  // "No flashing": nothing pulses or flashes

// Random picker (PickMsg)
enum class PickPhase : uint8_t { SPIN = 1, RESULT = 2 };
enum class PickKind : uint8_t { REMOTE = 1, GROUP = 2 };

// Quiz (QuestionMsg). Answer sets (A-D, Yes/No ...) are listed in common/quiz_sets.h.
enum class QuizPhase : uint8_t {
  NONE      = 0,  // no question yet
  OPEN      = 1,  // students can lock in an answer
  CLOSED    = 2,  // answers closed, the teacher is choosing the right one
  REVEAL    = 3,  // `correct` is the right answer
  CANCELLED = 4,  // the teacher undid starting this question
  // Fastest finger only (OPEN = "GO!", REVEAL = round over)
  ARMED     = 5,  // "Get ready": the teacher is reading; a press now is a false start
  TURN      = 6,  // order[turnIndex] is answering (turnIndex >= orderLen: nobody yet)
  // Number guess only
  GUESSED   = 7,  // lastWho guessed lastGuess: lastResult says higher or lower
};

// Number guess: what the last guess showed (QuestionMsg.lastResult)
enum GuessResult : uint8_t { GUESS_NONE = 0, GUESS_HIGHER = 1, GUESS_LOWER = 2, GUESS_RIGHT = 3 };
enum class QuizKind : uint8_t {
  CHOICE     = 1,  // multiple choice
  BUZZ       = 2,  // fastest finger, each remote for itself
  BUZZ_GROUP = 3,  // fastest group: the first press from each colour group counts
  CHOICE_GROUP = 4,  // group challenge: multiple choice, one answer per group
  NUMBER     = 8,  // number guess: fastest press dials a guess; the master says
                   // higher / lower. Each guess round is a new qNo.
                     // (the first member to lock in answers for the whole group)
  PRIVATE    = 5,  // one student answers alone: the first to press, or one the
                   // teacher picked. Works like BUZZ, but nobody can press while
                   // someone is answering.
  CONFIDENCE = 6,  // check for understanding: 1-5, anonymous, no right answer,
                   // no points (the master's "Check" screen). CLOSED = results.
  POLL       = 7,  // a vote with any answer set: anonymous, no right answer, no
                   // points (also on "Check"). CLOSED = the class's results.
};
constexpr uint16_t NO_ANSWER   = 0xFFFF;
constexpr uint16_t FALSE_START = 0xFFFE;  // buzz answer: pressed before GO (out for this round)
constexpr uint16_t MAX_BUZZ_MS = 59999;   // buzz answer: ms from GO to the press
constexpr uint8_t  NO_CORRECT  = 0xFF;
constexpr uint8_t  BUZZ_ORDER  = 12;      // presses listed in a QuestionMsg

// Colour groups: group numbers 1..MAX_GROUPS, 0 = not in a group.
// Names and colours are in common/groups.h.
constexpr uint8_t MAX_GROUPS = 8;

struct __attribute__((packed)) Header {
  uint8_t magic;     // PROTOCOL_MAGIC   (filled in by radioSend)
  uint8_t version;   // PROTOCOL_VERSION (filled in by radioSend)
  MsgType type;
  uint8_t remoteId;  // master->remote: who it is for (ID_ALL = everyone)
                     // remote->master: who sent it
  uint16_t seq;      // counts up on every send (filled in by radioSend)
};

// remote -> broadcast. remoteId = ID_NONE, or the ID it had before a reboot.
struct __attribute__((packed)) HelloMsg {
  Header hdr;
};

// master -> broadcast. hdr.remoteId = the new ID. Only the remote whose MAC
// matches `mac` takes it; it then remembers the sender as its master.
struct __attribute__((packed)) AssignIdMsg {
  Header  hdr;
  uint8_t mac[6];
};

// master -> remotes. hdr.seq identifies this ping.
struct __attribute__((packed)) PingMsg {
  Header hdr;
};

// remote -> master. pingSeq = hdr.seq of the PING being answered.
// The rest is what the remote has right now, so the master can resend
// anything it missed (broadcasts have no acknowledge):
//   r, g, b      the class colour from the last SET_COLOUR (the LED may show
//                something else for a while: group screen, a pick)
//   screenCmdNo  the last SET_SCREEN it received (0 = none)
//   dealNo       the last GROUPS deal it received (0 = none)
//   group        its group in that deal (0 = none)
//   pickNo       the last pick RESULT it received (0 = none)
//   flags        its settings (FLAG_CALM ...)
//   qNo, qStep   the last QUESTION it received (0 = none)
//   answer       its answer to that question (NO_ANSWER = none)
//   scoresNo     the last SCORES it received (0 = none)
//   lightsNo     the last LIGHTS round it received (0 = none), light its colour in it
//   helpWant     1 = wants help (request number helpReq), helpQueueNo the last
//                HELP_QUEUE it received
//   namesNo      the NAMES list it has every page of (0 = none), claimsNo the
//                last CLAIMS it received
struct __attribute__((packed)) PongMsg {
  Header   hdr;
  uint16_t pingSeq;
  uint8_t  r, g, b;
  uint16_t screenCmdNo;
  uint16_t dealNo;
  uint8_t  group;
  uint16_t pickNo;
  uint8_t  flags;
  uint16_t qNo;
  uint8_t  qStep;
  uint16_t answer;
  uint16_t scoresNo;
  uint16_t lightsNo;
  uint8_t  light;
  uint8_t  helpWant;
  uint8_t  helpReq;
  uint16_t helpQueueNo;
  uint16_t namesNo;
  uint16_t claimsNo;
};

// master -> remotes. 0-255 per channel, 0,0,0 = off.
struct __attribute__((packed)) SetColourMsg {
  Header  hdr;
  uint8_t r, g, b;
};

// master -> remotes (hdr.remoteId = ID_ALL, or one remote when resending).
// Each send has a new cmdNo. A remote obeys a cmdNo once: if a student then
// leaves the screen through the menu, resends of the same cmdNo don't pull
// them back.
struct __attribute__((packed)) SetScreenMsg {
  Header   hdr;
  uint16_t cmdNo;
  ScreenId screen;
  uint8_t  param;
};

// master -> all remotes, one packet for the whole class.
// groupOf[id] = group of remote `id` (0 = none). Each new deal has a new dealNo;
// a remote shows its group screen when it first sees a dealNo.
struct __attribute__((packed)) GroupsMsg {
  Header   hdr;
  uint16_t dealNo;
  uint8_t  groupOf[MAX_REMOTES + 1];  // [0] unused
};

// master -> remotes. SPIN: everyone shows "Picking..." while the master's
// roulette runs. RESULT: who was picked (value = remote ID, or group number).
// Same pickNo for both phases; a new pick has a new pickNo.
struct __attribute__((packed)) PickMsg {
  Header    hdr;
  uint16_t  pickNo;
  PickPhase phase;
  PickKind  kind;
  uint8_t   value;
};

// master -> remotes. Class-wide settings; each remote saves them in flash.
struct __attribute__((packed)) SettingsMsg {
  Header  hdr;
  uint8_t flags;  // FLAG_CALM ...
};

// master -> remotes. The question on show. qNo is new for every question;
// step counts every change to it (closing, revealing, undo, a new press in
// fastest finger), so a remote whose PONG reports an older step gets the
// latest state again. A new qNo (or step) brings the remote to its quiz screen.
//
// Fastest finger: each remote times its own press from the moment GO arrived,
// so radio retries can't change who was first. sinceGoMs lets a remote that
// gets GO late (a resend) start its clock at the real GO time.
struct __attribute__((packed)) QuestionMsg {
  Header    hdr;
  uint16_t  qNo;
  uint8_t   step;
  QuizPhase phase;
  QuizKind  kind;
  uint8_t   answerSet;  // CHOICE: index into ANSWER_SETS (common/quiz_sets.h)
  uint8_t   correct;    // REVEAL: CHOICE = the right answer; BUZZ = who got it
                        // (remote ID or group); NO_CORRECT = nobody
  uint16_t  sinceGoMs;  // BUZZ, OPEN/TURN: ms since GO when this was sent
  uint8_t   turnIndex;  // BUZZ: whose turn in order[] (>= orderLen: nobody's)
  uint8_t   orderLen;
  uint8_t   order[BUZZ_ORDER];  // BUZZ: who pressed, fastest first (remote IDs or groups)
  uint8_t   groupAnswer[MAX_GROUPS + 1];  // CHOICE_GROUP: each group's answer (0xFF = none)
  // Answer timer (OPEN only: answering, or waiting for the first press).
  // timerS = 0: no timer. timeLeftMs = what was left when this was sent.
  uint8_t   timerS;
  uint16_t  timeLeftMs;
  uint8_t   tally[5];   // CLOSED / REVEAL: how many chose each option (the class chart)
  // Number guess (kind NUMBER). The secret is only sent once it's revealed.
  uint8_t   digits;     // how many digits the secret has (1-4)
  uint8_t   guessSeq;   // changes with every new turn: a GUESS must carry it
  uint16_t  low, high;  // what's still possible (from the guesses so far)
  uint16_t  lastGuess;
  uint8_t   lastWho;    // remote ID (0 = no guess yet)
  uint8_t   lastResult; // GuessResult
  uint16_t  secret;     // REVEAL only
  // Elimination game (any kind of question can be part of one)
  uint8_t   elim;       // ELIM_NONE / ELIM_ON / ELIM_OVER
  uint8_t   inMask[(MAX_REMOTES + 8) / 8];  // bit id: still in (ELIM_OVER: the winners)
  uint8_t   left;       // how many are still in
  uint8_t   noneOut;    // REVEAL: everyone still in got it wrong, so nobody went out
};
enum ElimState : uint8_t { ELIM_NONE = 0, ELIM_ON = 1, ELIM_OVER = 2 };
inline bool maskHas(const uint8_t* mask, uint8_t id) { return mask[id / 8] & (1 << (id % 8)); }

// remote -> master. Number guess: the turn holder's guess (resent until the
// QUESTION shows it, or the turn moves on).
struct __attribute__((packed)) GuessMsg {
  Header   hdr;
  uint16_t qNo;
  uint8_t  guessSeq;
  uint16_t guess;
};

// remote -> master (unicast). Resent every 400 ms until an ANSWER_ACK comes.
// CHOICE: answer = 0 for the first option (A / YES / TRUE), 1 for the second ...
// BUZZ:   answer = ms from GO to the press (0..MAX_BUZZ_MS), or FALSE_START
struct __attribute__((packed)) AnswerMsg {
  Header   hdr;
  uint16_t qNo;
  uint16_t answer;
};

// master -> one remote. accepted = 0: answers had already closed ("too late").
// answer = the answer the master has for it.
struct __attribute__((packed)) AnswerAckMsg {
  Header   hdr;
  uint16_t qNo;
  uint16_t answer;
  uint8_t  accepted;
};

// master -> all remotes. Everyone's points; scoresNo changes with every change.
// Group points belong to the current deal of groups (reset when groups are dealt).
struct __attribute__((packed)) ScoresMsg {
  Header   hdr;
  uint16_t scoresNo;
  uint16_t remote[MAX_REMOTES + 1];  // [0] unused
  uint16_t group[MAX_GROUPS + 1];    // [0] unused
};

// remote -> master. Sent at once when the student changes it; every PONG
// carries it too, so a lost one is fixed on the next ping.
struct __attribute__((packed)) LightMsg {
  Header   hdr;
  uint16_t lightsNo;  // the round it belongs to (an old round's is ignored)
  uint8_t  light;     // Light
};

// master -> all remotes. The current round of traffic lights. A new lightsNo
// means "cleared": every remote goes back to no colour. Resent to anyone whose
// PONG shows an older round.
struct __attribute__((packed)) LightsMsg {
  Header   hdr;
  uint16_t lightsNo;
};

// remote -> master. Asking for help (want = 1) or leaving the queue (0).
// req goes up by one each time the student asks (never 0), so an old request
// that was already answered isn't put back in the queue.
struct __attribute__((packed)) HelpMsg {
  Header  hdr;
  uint8_t want;
  uint8_t req;
};

// master -> all remotes. Who's waiting, first in line first.
struct __attribute__((packed)) HelpQueueMsg {
  Header   hdr;
  uint16_t queueNo;  // changes with every change
  uint8_t  len;
  uint8_t  ids[MAX_REMOTES];
};

// master -> one remote. coming = 1: the teacher is on the way for request req
// (it leaves the queue). coming = 0: undone, it's back in line.
struct __attribute__((packed)) HelpDoneMsg {
  Header  hdr;
  uint8_t req;
  uint8_t coming;
};

// Student names. The teacher chooses a class on the master; every remote gets
// its names and the student picks theirs. A new namesNo = a new class (or the
// same one sent again): everyone chooses again. count 0 = no class (IDs only).
constexpr uint8_t MAX_NAME_LEN = 10;
constexpr uint8_t NAMES_PER_PAGE = 16;
constexpr uint8_t NO_NAME = 0xFF;

// master -> all remotes. One page of the class list (pages = count / 16, rounded up).
struct __attribute__((packed)) NamesMsg {
  Header   hdr;
  uint16_t namesNo;
  uint8_t  count;      // names in the whole class (0..MAX_REMOTES)
  uint8_t  page;
  char     className[9];
  char     names[NAMES_PER_PAGE][MAX_NAME_LEN + 1];  // names[i] is number page*16 + i
};

// remote -> master. The name the student picked (index in the list), or
// NO_NAME to let theirs go (picked the wrong one). Resent until CLAIMS shows it.
struct __attribute__((packed)) ClaimMsg {
  Header   hdr;
  uint16_t namesNo;
  uint8_t  name;
};

// master -> all remotes. nameOf[id] = the name remote `id` has (NO_NAME = none).
struct __attribute__((packed)) ClaimsMsg {
  Header   hdr;
  uint16_t namesNo;
  uint16_t claimsNo;   // changes with every change
  uint8_t  nameOf[MAX_REMOTES + 1];
};

// ESP-NOW can carry at most 250 bytes in one packet.
constexpr unsigned MAX_PACKET = 250;
static_assert(sizeof(Header) == 6, "Header layout changed - bump PROTOCOL_VERSION");
static_assert(sizeof(HelloMsg)     <= MAX_PACKET, "message too big");
static_assert(sizeof(AssignIdMsg)  <= MAX_PACKET, "message too big");
static_assert(sizeof(PingMsg)      <= MAX_PACKET, "message too big");
static_assert(sizeof(PongMsg)      <= MAX_PACKET, "message too big");
static_assert(sizeof(SetColourMsg) <= MAX_PACKET, "message too big");
static_assert(sizeof(SetScreenMsg) <= MAX_PACKET, "message too big");
static_assert(sizeof(GroupsMsg)    <= MAX_PACKET, "message too big");
static_assert(sizeof(PickMsg)      <= MAX_PACKET, "message too big");
static_assert(sizeof(SettingsMsg)  <= MAX_PACKET, "message too big");
static_assert(sizeof(QuestionMsg)  <= MAX_PACKET, "message too big");
static_assert(sizeof(AnswerMsg)    <= MAX_PACKET, "message too big");
static_assert(sizeof(AnswerAckMsg) <= MAX_PACKET, "message too big");
static_assert(sizeof(ScoresMsg)    <= MAX_PACKET, "message too big");
static_assert(sizeof(LightMsg)     <= MAX_PACKET, "message too big");
static_assert(sizeof(LightsMsg)    <= MAX_PACKET, "message too big");
static_assert(sizeof(HelpMsg)      <= MAX_PACKET, "message too big");
static_assert(sizeof(HelpQueueMsg) <= MAX_PACKET, "message too big");
static_assert(sizeof(HelpDoneMsg)  <= MAX_PACKET, "message too big");
static_assert(sizeof(GuessMsg)     <= MAX_PACKET, "message too big");
static_assert(sizeof(NamesMsg)     <= MAX_PACKET, "message too big");
static_assert(sizeof(ClaimMsg)     <= MAX_PACKET, "message too big");
static_assert(sizeof(ClaimsMsg)    <= MAX_PACKET, "message too big");

}  // namespace proto
