#!/bin/bash
# swiprof report: a profile written by swiprof.so as tables (Markdown).
#   qemu/swiprof/report.sh PROFILE.tsv [N]
# N: rows in the SWI tables (default 25). OS_CallAVector is shown by vector,
# OS_Byte, OS_Word and OS_SpriteOp by reason code (r0). The SWI names and the module
# list come from RISC OS itself (names.bas, run once with bin/rol-run;
# kept as PROFILE.tsv.names and PROFILE.tsv.modules next to the profile).
# Instruction counts are guest ARM instructions (exact, the same on any
# host); times are host times under QEMU and include its own work.
#
# Copyright (c) 2026 Rad Restoration. MIT licence (see LICENSE).
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
prof=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
rows=${2:-25}
if [ ! -s "$prof.names" ] || [ ! -s "$prof.modules" ]; then
  w=$(mktemp -d)
  awk -F'\t' '$1 ~ /^[0-9a-f]+$/ && length($1) == 5 {print $1}
    $1 ~ /^2[0-9a-f]+$/ && length($1) == 7 {print "0" substr($1, 2, 4)}' "$prof" | sort -u > "$w/swis"
  cp "$HERE/names.bas" "$w/names,fff"
  "$HERE/../../bin/rol-run" -C "$w" -c 'BASIC -quit names' > /dev/null
  cp "$w/swinames" "$prof.names"; cp "$w/modules" "$prof.modules"
  rm -rf "$w"
fi
awk -F'\t' -v namesf="$prof.names" -v modsf="$prof.modules" '
function hex(h,   i, v) { v = 0; h = tolower(h); for (i = 1; i <= length(h); i++) v = v * 16 + index("0123456789abcdef", substr(h, i, 1)) - 1; return v }
function nm2(k,   v, b) {             # a key as the SWI tables name it
  if (length(k) == 7 && substr(k, 1, 1) == "2") { b = "0" substr(k, 2, 4); return (name[b] != "" ? name[b] : "&" toupper(b)) " " hex(substr(k, 6)) }
  if (length(k) == 7) { v = hex(substr(k, 6)); return "OS_CallAVector " (vec[v + 1] != "" ? vec[v + 1] : "&" substr(k, 6)) }
  return name[k] != "" ? name[k] : "&" toupper(k)
}
function pct(a, b) { return b ? sprintf("%.1f", 100 * a / b) : "0" }
function mil(a) { return sprintf("%.1f", a / 1e6) }
BEGIN {
  split("UserV ErrorV IrqV WrchV RdchV CliV ByteV WordV FileV ArgsV BGetV BPutV GBPBV FindV ReadLineV FSCV EventV UPTV NETV KEYV INSV REMV CNPV UKVDU23V UKSWIV UKPLOTV MouseV VDUXV TickerV UpCallV ChangeEnvironmentV SpriteV DrawV EconetV ColourV PaletteV SerialV FontV PointerV TimeShareV &28 &29 GraphicsV UnthreadV &2C SeriousErrorV", vec, " ")
  while ((getline l < namesf) > 0) { split(l, f, "\t"); name[f[1]] = f[2] }
  nm = 0
  while ((getline l < modsf) > 0) {
    split(l, f, "\t"); mb[nm] = hex(f[1]); ms[nm] = hex(f[2]); mt[nm] = f[3]
    if (mb[nm] > hex("20810000") && (!kend || mb[nm] < kend)) kend = mb[nm]
    nm++
  }
}
/^# swiprof/ { total = $3; totalns = $5; next }
/^# pages/ { pages = 1; next }
/^# calls/ { pages = 0; edges = 1; next }
$1 == "swi" || $1 == "page" || $1 == "caller" { next }
edges { ec[$1 "\t" $2] = $3; next }
!pages {
  if (length($1) == 7 && substr($1, 1, 1) == "2") {   # by reason code
    b = "0" substr($1, 2, 4)
    n = (name[b] != "" ? name[b] : "&" toupper(b)) " " hex(substr($1, 6))
    g = n; sub(/_.*/, "", g)
  } else if (length($1) == 7) {        # OS_CallAVector, by vector
    v = hex(substr($1, 6)); vn = vec[v + 1] != "" ? vec[v + 1] : "&" substr($1, 6)
    n = "OS_CallAVector " vn; g = vn
  } else {
    n = name[$1] != "" ? name[$1] : "&" toupper($1)
    g = n; sub(/_.*/, "", g); if (g == n) g = "(unnamed)"
  }
  sw[n] = 1; calls[n] = $2; noret[n] = $3; nested[n] = $4
  incl[n] = $5; self[n] = $6; incl_ns[n] = $7; self_ns[n] = $8
  gself[g] += $6; gcalls[g] += $2; gns[g] += $8
  sumself += $6
  next
}
pages {
  a = hex($1); m = ""
  for (i = 0; i < nm; i++) if (a + 255 >= mb[i] && a < mb[i] + ms[i]) { m = mt[i]; break }
  if (m == "UtilityModule") m = "(Kernel)"     # the Kernel code is in it
  if (m == "") {
    if (a >= hex("20800000") && a < hex("20810000")) m = "(HAL, Linux port)"
    else if (a >= hex("20810000") && a < kend) m = "(Kernel)"
    else if (a >= hex("20800000") && a < hex("20c00000")) m = "(ROM, other)"
    else if (a >= hex("20500000") && a < hex("20600000")) m = "(Kernel workspace: code copied to RAM)"
    else if (a < hex("20000000")) m = "(application space)"
    else m = "(RMA blocks not in a module: generated code)"
  }
  pic[m] += $2; ptr[m] += $3; trans += $3
}
END {
  # tagged rows: section, sort key, the table row; sorted and cut below
  printf "0\t0\tTotal: %s M guest instructions, %.1f s host time, %s M of them inside SWIs (self); %d blocks translated.\n", mil(total), totalns / 1e9, mil(sumself), trans
  print "1\t9e99\t"; print "1\t9e98\t### SWIs by instructions inside them (self: less the SWIs they call)"; print "1\t9e97\t"
  print "1\t9e96\t| SWI | calls | self M instr | self % | instr/call (incl.) | incl. M instr | host ms (incl.) |"
  print "1\t9e95\t|---|---:|---:|---:|---:|---:|---:|"
  for (n in sw)
    printf "1\t%d\t| %s | %d%s | %s | %s | %d | %s | %.0f |\n", self[n], n, calls[n],
      nested[n] ? " (" nested[n] " nested)" : "", mil(self[n]), pct(self[n], total),
      calls[n] - noret[n] ? incl[n] / (calls[n] - noret[n]) : 0, mil(incl[n]), incl_ns[n] / 1e6
  print "2\t9e99\t"; print "2\t9e98\t### By SWI prefix (module; vectored calls by vector), self instructions"; print "2\t9e97\t"
  print "2\t9e96\t| prefix | calls | self M instr | % of all |"
  print "2\t9e95\t|---|---:|---:|---:|"
  for (g in gself) printf "2\t%d\t| %s | %d | %s | %s |\n", gself[g], g, gcalls[g], mil(gself[g]), pct(gself[g], total)
  print "3\t9e99\t"; print "3\t9e98\t### Where the instructions ran (code address, by module)"; print "3\t9e97\t"
  print "3\t9e96\t| code in | M instr | % of all | blocks translated |"
  print "3\t9e95\t|---|---:|---:|---:|"
  for (m in pic) printf "3\t%d\t| %s | %s | %s | %d |\n", pic[m], m, mil(pic[m]), pct(pic[m], total), ptr[m]
  print "4\t9e99\t"; print "4\t9e98\t### Which SWIs call which (SWIs a C version would call back into ARM code)"; print "4\t9e97\t"
  print "4\t9e96\t| caller | SWI called | calls | per call of the caller |"
  print "4\t9e95\t|---|---|---:|---:|"
  for (e in ec) {
    split(e, f, "\t"); a = nm2(f[1]); b = nm2(f[2])
    printf "4\t%d\t| %s | %s | %d | %.1f |\n", ec[e], a, b, ec[e], calls[a] ? ec[e] / calls[a] : 0
  }
}' "$prof" | sort -t "$(printf '\t')" -k1,1n -k2,2gr | awk -F'\t' -v rows="$rows" '
{ if ($1 != s) { s = $1; k = 0 } if (k++ < rows + 5) { sub(/^[^\t]*\t[^\t]*\t/, ""); print } }'
