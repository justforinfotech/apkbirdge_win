package org.apkbridge.fixture;
final class ScoreMath {
    static int apply(int previous, int delta) { return previous + delta; }
    static int activeScore(int previous, int delta, int round, int rounds) {
        if (round > rounds) return previous;
        int result = previous + delta;
        return result < 0 ? 0 : result;
    }
    static int winner(int left, int right) {
        if (left > right) return 1;
        if (left < right) return 2;
        return 0;
    }
}
