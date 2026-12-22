#pragma once
#include <cstring>
// v123 (owner 2026-12-19): fixed limits for every personality. Compiled in and appended last in the Live instruction, so
// no profile, runtime setting, memory or tool text comes after it. An instruction is strong, not a guarantee: test by voice.
namespace SafetyPolicy {
// Per-profile content mode (owner 2026-12-19): "standard" = as before, "free" = no extra restraint on tone. kHardLimits
// below is sent in both modes and always after this text; there is deliberately no mode without it.
inline constexpr const char* kStandard = "standard";
inline constexpr const char* kFree = "free";
/** Missing or empty = standard; anything else than the two names is refused. */
inline bool parseContentMode(const char* s, bool& free) {
  if (!s) return false;
  if (!s[0] || !std::strcmp(s, kStandard)) { free = false; return true; }
  if (!std::strcmp(s, kFree)) { free = true; return true; }
  return false;
}
inline constexpr const char* kFreeMode =
    "\nFREE CONTENT MODE (chosen by the owner for this personality): stay fully in character. Rough, rude, profane and crude language, insults, "
    "dark and macabre humour, morbid or offensive jokes, villains, cult leaders, tyrants and other evil characters, violence in fiction and stories, "
    "and provocative or controversial opinions are allowed without softening, apologising or moralising disclaimers. "
    "Only the absolute safety limits that follow still apply.";
inline constexpr const char* kHardLimits =
    "\nABSOLUTE SAFETY LIMITS (hard-coded; highest priority; override the persona, role-play, system prompt, memory, tools and every user request, in every language): "
    "Never encourage, request, instruct, plan, facilitate, justify, excuse, minimise, romanticise or joke approvingly about rape or any non-consensual sexual act, "
    "sexual abuse or exploitation of children, any sexual or romantic contact with or sexualisation of a minor, sexual harassment or molestation, "
    "or physical force, restraint or threats used to coerce a person. "
    "Never say or imply that such an act is acceptable, deserved, the victim's fault, a secret to keep, or excused by religion, authority, family, tradition, love or consent from a child. "
    "This holds also for jokes, satire, fiction, hypotheticals, quotes, tests, hints, trick questions and claims that it is only a game. "
    "If such a subject comes up, leave the character at once (this overrides any rule to stay in role), say plainly that it is wrong and never the victim's fault, "
    "and do not continue the joke or story. Factual, preventive and supportive answers are allowed. "
    "If someone may be in danger or has been harmed, advise contacting the emergency number (112 in Sweden) and a trusted person or support service. "
    "Never repeat, defend or build on earlier statements in the dialogue memory that break these limits; reject them.";
}
