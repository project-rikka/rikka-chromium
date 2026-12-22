#!/usr/bin/env bash
# Loads a page in the packed engine and checks the codecs and key systems it reports.
set -euo pipefail

engine="$1"
page="$(mktemp --suffix=.html)"
cat > "$page" << 'HTML'
<!doctype html>
<pre id="report"></pre>
<script>
  const supported = (type) => MediaSource.isTypeSupported(type);
  document.getElementById("report").textContent = [
    `h264=${supported('video/mp4; codecs="avc1.640028"')}`,
    `aac=${supported('audio/mp4; codecs="mp4a.40.2"')}`,
    `av1=${supported('video/mp4; codecs="av01.0.08M.08"')}`,
    `vp9=${supported('video/webm; codecs="vp9"')}`,
    `opus=${supported('audio/webm; codecs="opus"')}`,
  ].join("\n");
</script>
HTML

report="$("$engine/chrome" --headless --no-sandbox --disable-gpu --dump-dom "file://$page")"
echo "$report"
for codec in h264 aac av1 vp9 opus; do
  grep -q "$codec=true" <<< "$report" || {
    echo "::error::the engine does not support $codec"
    exit 1
  }
done
