// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Text.RegularExpressions;

namespace Gyro4AllManager.Core;

public sealed record MarkdownSpan(string Text, bool Bold, bool Italic);

/// <summary>One line of text. Marker: "•" or "1." in a list, else "". No spans: an empty line.</summary>
public sealed record MarkdownLine(string Marker, int Indent, List<MarkdownSpan> Spans);

/// <summary>
/// The part of markdown the notices use: **bold**, *italic* (or __ and _), lists ("- ", "1. ", two spaces more for a list inside) and
/// line breaks (a new line or &lt;br/&gt;). Anything else stays as written; a backslash keeps a * or _ as it is.
/// </summary>
public static partial class Markdown
{
    public static List<MarkdownLine> Parse(string text) =>
        [.. Breaks().Split(text.Trim()).Select(line =>
        {
            var item = ListItem().Match(line);
            if (!item.Success) return new MarkdownLine("", 0, Spans(line.Trim()));
            var number = item.Groups["number"].Value;
            return new MarkdownLine(number.Length > 0 ? number + "." : "•", item.Groups["indent"].Length / 2, Spans(item.Groups["text"].Value.Trim()));
        })];

    static List<MarkdownSpan> Spans(string text, bool bold = false, bool italic = false)
    {
        var spans = new List<MarkdownSpan>();
        var from = 0;
        foreach (Match match in Inline().Matches(text))
        {
            Plain(text[from..match.Index]);
            from = match.Index + match.Length;
            if (match.Groups["escaped"] is { Success: true } escaped) Plain(escaped.Value);
            else if (match.Groups["bold"] is { Success: true } strong) spans.AddRange(Spans(strong.Value, true, italic));
            else spans.AddRange(Spans(match.Groups["italic"].Value, bold, true));
        }
        Plain(text[from..]);
        return spans;

        void Plain(string part) { if (part.Length > 0) spans.Add(new(part, bold, italic)); }
    }

    [GeneratedRegex(@"\r?\n|<br\s*/?>", RegexOptions.IgnoreCase)] private static partial Regex Breaks();
    [GeneratedRegex(@"^(?<indent>\s*)(?:[-*+]|(?<number>\d+)[.)])\s+(?<text>.+)$")] private static partial Regex ListItem();
    // An underscore inside a word (a file's name) is not italic; a * between spaces is a plain one.
    [GeneratedRegex(@"\\(?<escaped>[*_\\])" +
                    @"|\*\*(?=\S)(?<bold>(?:\\.|[^\\])+?)(?<=\S)\*\*(?!\*)|(?<!\w)__(?=\S)(?<bold>(?:\\.|[^\\])+?)(?<=\S)__(?!\w)" +
                    @"|(?<!\*)\*(?![*\s])(?<italic>(?:\\.|[^\\])+?)(?<=\S)\*(?!\*)|(?<!\w)_(?=\S)(?<italic>(?:\\.|[^\\])+?)(?<=\S)_(?!\w)")]
    private static partial Regex Inline();
}
