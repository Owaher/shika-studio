#pragma once

// Opt-in editor micro-timing: set the environment variable SHIKA_EDITOR_TIMING=1 before starting the editor.
// Unset, nothing is measured or printed.

#include "core/os/os.h"
#include "core/string/print_string.h"
#include "core/string/ustring.h"
#include "core/variant/variant.h"

namespace StudioEditTiming {

inline bool enabled() {
	static const bool on = OS::get_singleton()->get_environment("SHIKA_EDITOR_TIMING") == "1";
	return on;
}

inline uint64_t now() {
	return OS::get_singleton()->get_ticks_usec();
}

inline double ms_since(uint64_t p_start) {
	return (now() - p_start) / 1000.0;
}

// Prints how long the enclosing block took.
struct Scope {
	const char *name = nullptr;
	uint64_t start = 0;

	Scope(const char *p_name, bool p_on = true) {
		if (p_on && enabled()) {
			name = p_name;
			start = now();
		}
	}
	~Scope() {
		if (name) {
			print_line(vformat("[shika-timing] %s %.2f ms", name, ms_since(start)));
		}
	}
};

// Consecutive stages of one rebuild: each mark() takes the time since the last one.
struct Stages {
	uint64_t first = 0;
	uint64_t last = 0;
	String report;
	int objects = 0;
	int solids = 0;

	void start() {
		first = last = now();
	}
	void add(const char *p_name, uint64_t p_usec) {
		report += vformat(" %s=%.1f", p_name, p_usec / 1000.0);
	}
	// p_excluded_usec is left out, to be reported with add().
	void mark(const char *p_name, uint64_t p_excluded_usec = 0) {
		const uint64_t at = now();
		add(p_name, at - last - p_excluded_usec);
		last = at;
	}
	double total_ms() const {
		return ms_since(first);
	}
};

} // namespace StudioEditTiming
