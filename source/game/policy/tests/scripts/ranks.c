/* The policy suite's scripts, each export the function of one that ranks by a fact, or fails in a way of
 * its own. They see none of the game's types, so they are built against no bindings: the import is all
 * a policy script needs. */
#include <stdint.h>

#define EXPORT(name) __attribute__((export_name(name)))

__attribute__((import_module("jettison"), import_name("input"))) double jettison_input(
    const char *name, uint32_t size);

#define FACT(name) jettison_input(name, sizeof(name) - 1)

static const double kFull = 10000.0;

EXPORT("richest") double richest(void)
{
	return FACT("rate");
}

EXPORT("poorest") double poorest(void)
{
	return kFull + 1.0 - FACT("rate") > kFull ? kFull : kFull + 1.0 - FACT("rate");
}

EXPORT("even") double even(void)
{
	return 5000.0;
}

EXPORT("none") double none(void)
{
	return 0.0;
}

/* 10,000 where every fact is a whole number within its range, and a trap where one is not. */
EXPORT("bounded") double bounded(void)
{
	const double facts[] = {FACT("rate"),     FACT("profit"),    FACT("margin"),        FACT("load"),
	                        FACT("duration"), FACT("sourceAge"), FACT("destinationAge")};
	for (uint32_t at = 0; at < sizeof(facts) / sizeof(facts[0]); ++at)
		if (facts[at] < 0.0 || facts[at] > kFull || facts[at] != (double)(int32_t)facts[at])
			__builtin_trap();
	return kFull;
}

EXPORT("half") double half(void)
{
	return FACT("rate") + 0.75;
}

EXPORT("trap") double trap(void)
{
	__builtin_trap();
}

EXPORT("endless") double endless(void)
{
	for (volatile uint32_t turns = 0;; ++turns)
		;
}

EXPORT("nan") double nan(void)
{
	return __builtin_nan("");
}

EXPORT("infinite") double infinite(void)
{
	return __builtin_inf();
}

EXPORT("over") double over(void)
{
	return kFull + 1.0;
}

EXPORT("negative") double negative(void)
{
	return -1.0;
}

/* Asks for what no script is told. */
EXPORT("prying") double prying(void)
{
	return FACT("balance");
}

/* Traps on every trade but the one that makes the most an hour. */
EXPORT("picky") double picky(void)
{
	if (FACT("rate") < kFull)
		__builtin_trap();
	return 1.0;
}
