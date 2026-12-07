package dev.kanade.ime;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * 頻出英単語リスト(en_words.txt)による軽量オフライン英語サジェスト。Android API を使わない。
 */
public final class EnglishSuggester {
    private volatile String[] words = new String[0];

    public void load(InputStream in) throws IOException {
        List<String> list = new ArrayList<>(10000);
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(in, StandardCharsets.US_ASCII))) {
            String line;
            while ((line = reader.readLine()) != null) {
                String w = line.trim();
                if (!w.isEmpty()) {
                    list.add(w);
                }
            }
        }
        words = list.toArray(new String[0]);
    }

    public String[] suggest(String prefix, int limit) {
        if (prefix == null || prefix.isEmpty() || limit <= 0) {
            return new String[0];
        }
        String[] dict = words;
        if (dict.length == 0) {
            return new String[0];
        }
        for (int i = 0; i < prefix.length(); i++) {
            char c = prefix.charAt(i);
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
                return new String[0];
            }
        }
        boolean allUpper = prefix.length() >= 2 && prefix.equals(prefix.toUpperCase(Locale.US));
        boolean firstUpper = !allUpper && Character.isUpperCase(prefix.charAt(0));
        String lower = prefix.toLowerCase(Locale.US);

        List<String> out = new ArrayList<>(limit);
        String exact = null;
        for (String w : dict) {
            if (w.equals(lower)) {
                exact = formatCase(w, allUpper, firstUpper);
            } else if (w.startsWith(lower)) {
                out.add(formatCase(w, allUpper, firstUpper));
                if (out.size() >= limit) {
                    break;
                }
            }
        }
        if (exact != null) {
            out.add(0, exact);
            if (out.size() > limit) {
                out.remove(out.size() - 1);
            }
        }
        return out.toArray(new String[0]);
    }

    private static String formatCase(String word, boolean allUpper, boolean firstUpper) {
        if (allUpper) {
            return word.toUpperCase(Locale.US);
        }
        if (firstUpper && !word.isEmpty()) {
            return Character.toUpperCase(word.charAt(0)) + word.substring(1);
        }
        return word;
    }
}
