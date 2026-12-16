# the reason of the check against SHA256SUMS, in English, put back into what is said of a file that nothing signed vouches for
# fails: 1
PAIRS = [("lines.append(sentences(T('Nothing signed by LibreELEC Hades vouches for this file.'), origin_text(v.sums)))",
          "lines.append(sentences(T('Nothing signed by LibreELEC Hades vouches for this file.'), v.sums.why))")]
