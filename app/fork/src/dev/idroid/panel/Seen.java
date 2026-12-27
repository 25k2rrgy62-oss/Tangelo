// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;

/**
 * What was shown in a while of the automatic test (AutoTest), in ms from the times pictures came
 * at, in ns. `slow` ones came more than two and a half refreshes after the one before: one at
 * least was left out, whatever the phase the times were taken in.
 */
final class Seen {
    static final double REFRESH_MS = 1000 / 120.0;

    int count, slow;
    double first, span, longest;

    static Seen of(long from, List<Long> times) {
        Seen s = new Seen();
        s.count = times.size();
        if (s.count == 0) return s;
        s.first = ms(from, times.get(0));
        s.span = ms(times.get(0), times.get(s.count - 1));
        for (int i = 1; i < s.count; i++) {
            double gap = ms(times.get(i - 1), times.get(i));
            s.longest = Math.max(s.longest, gap);
            if (gap > 2.5 * REFRESH_MS) s.slow++;
        }
        return s;
    }

    String words(String name) {
        return count == 0 ? "no picture" : String.format(Locale.ROOT, "%s %.0f ms, %d in %.0f ms, the longest pause %.0f ms, %d over %.0f",
                name, first, count, span, longest, slow, 2.5 * REFRESH_MS);
    }

    /** What a `share` of the values is no more than. */
    static double part(List<Double> of, double share) {
        if (of.isEmpty()) return 0;
        List<Double> sorted = new ArrayList<>(of);
        Collections.sort(sorted);
        return sorted.get((int) Math.min(sorted.size() - 1, sorted.size() * share));
    }

    static double ms(long from, long to) {
        return (to - from) / 1e6;
    }
}
