package io.snesrecomp.menu;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * Settings that come with a pack the player adds (docs/GPU_HD_MODE7.md). The
 * app holds none of them: their names, choices, explanations and values are the
 * text in the pack.
 */
public final class MenuPack {
    static final class Choice {
        final int id, value;
        final String name, help;
        Choice(int id, int value, String name, String help) {
            this.id = id; this.value = value; this.name = name; this.help = help;
        }
    }

    static final class Setting {
        final String key, name;
        /** The title does it, not the engine's Mode 7 renderer. */
        final boolean own;
        final List<Choice> choices = new ArrayList<>();
        Setting(String key, String name, boolean own) { this.key = key; this.name = name; this.own = own; }

        /** The place of the choice with this id; the first when there is none. */
        int find(int id) {
            for (int i = 0; i < choices.size(); i++) if (choices.get(i).id == id) return i;
            return 0;
        }
    }

    final List<Setting> settings = new ArrayList<>();

    private MenuPack() { }

    /** Whether the file is a pack with settings, and not an older one. */
    public static boolean has(File file) { return read(file) != null; }

    /** The end of the file: menu, shader, "M7X1", and their two lengths. */
    static MenuPack read(File file) {
        if (file == null) return null;
        try (RandomAccessFile f = new RandomAccessFile(file, "r")) {
            long end = f.length() - 12;
            if (end < 0) return null;
            f.seek(end);
            byte[] magic = new byte[4];
            f.readFully(magic);
            long menu = Integer.reverseBytes(f.readInt()), shader = Integer.reverseBytes(f.readInt());
            if (!new String(magic, StandardCharsets.US_ASCII).equals("M7X1")) return null;
            if (menu <= 0 || menu > 1 << 16 || shader < 0 || menu + shader > end) return null;
            f.seek(end - shader - menu);
            byte[] text = new byte[(int) menu];
            f.readFully(text);
            MenuPack pack = new MenuPack();
            pack.parse(new String(text, StandardCharsets.UTF_8));
            return pack.settings.isEmpty() ? null : pack;
        } catch (IOException | RuntimeException e) {
            return null;
        }
    }

    /** The settings of all these files as one: the first is the engine's pack, and the
     *  others hold settings for the title itself. Null when there are none. */
    static MenuPack read(File first, File... others) {
        MenuPack all = read(first);
        for (File f : others) {
            MenuPack more = read(f);
            if (more == null) continue;
            more.settings.removeIf(s -> !s.own);
            if (all == null) all = more;
            else all.settings.addAll(more.settings);
        }
        return all == null || all.settings.isEmpty() ? null : all;
    }

    /** "setting, key, name", then its choices: "id, value, name, help"; tabs between.
     *  "own" for "setting": for the title itself. Those stand first in the pack, where
     *  menus from before them skip the choices, and last in the menu. */
    private void parse(String text) {
        for (String line : text.split("\n")) {
            String[] f = line.split("\t", -1);
            if (f.length == 3 && (f[0].equals("setting") || f[0].equals("own")))
                settings.add(new Setting(f[1], f[2], f[0].equals("own")));
            else if (f.length == 4 && !settings.isEmpty())
                settings.get(settings.size() - 1).choices.add(
                        new Choice(Integer.parseInt(f[0]), Integer.decode(f[1]), f[2], f[3]));
        }
        settings.removeIf(s -> s.choices.isEmpty());
        settings.sort((a, b) -> Boolean.compare(a.own, b.own));
    }
}
