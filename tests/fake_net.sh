#!/bin/sh
# A stand-in for the internet, for imclock's tests and screen scripts:  imclock --through tests/fake_net.sh
# It is run as  fake_net.sh URL  and prints the page for it (exit 0), or exit 4 for "404", or any other code for "failed".
# The place search answers for "wich" (two places), "lon" (two), "many" (eight), "slow" (after 2 s), "fail" (fails); anything else finds nothing.
# Environment:  FAKE_OFFLINE=1  nothing answers;  FAKE_ALERTS=none (default) | tornado | long (three, one very long) | outside (the alerts service has no answer for this place)
#  FAKE_WIND_SPEED (default 14.2) and FAKE_WIND_FROM (degrees, default 315) set the wind
case "$1" in
  probe://*)
    [ "${FAKE_OFFLINE:-0}" = 1 ] && exit 1
    exit 0 ;;
  https://api.open-meteo.com/*)
    [ "${FAKE_OFFLINE:-0}" = 1 ] && exit 1
    now=$(date +%s)
    start=$(( now / 3600 * 3600 - 7200 ))
    times=; temps=; rains=; i=0
    while [ $i -lt 48 ]; do
      t=$(( start + i * 3600 ))
      hour=$(date -d "@$t" +%H | sed 's/^0//')
      [ -z "$hour" ] && hour=0
      temp=$(awk -v h="$hour" 'BEGIN { printf "%.1f", 52 + 14 * sin((h - 9) * 3.14159265 / 12) }')
      case $i in 8|9) rain=25 ;; 10) rain=55 ;; 11) rain=80 ;; 12) rain=60 ;; 13) rain=30 ;; *) rain=$(( i % 3 * 5 )) ;; esac
      times="$times${times:+,}$t"; temps="$temps${temps:+,}$temp"; rains="$rains${rains:+,}$rain"
      i=$(( i + 1 ))
    done
    printf '{"current":{"time":%s,"temperature_2m":61.4,"weather_code":2,"wind_speed_10m":%s,"wind_direction_10m":%s},"hourly":{"time":[%s],"temperature_2m":[%s],"precipitation_probability":[%s]}}\n' "$now" "${FAKE_WIND_SPEED:-14.2}" "${FAKE_WIND_FROM:-315}" "$times" "$temps" "$rains" ;;
  https://geocoding-api.open-meteo.com/*)
    [ "${FAKE_OFFLINE:-0}" = 1 ] && exit 1
    q=$(printf '%s' "$1" | sed -n 's/.*[?&]name=\([^&]*\).*/\1/p' | tr 'A-Z' 'a-z')
    case "$q" in
      wich*) echo '{"results":[{"name":"Wichita","latitude":37.69224,"longitude":-97.33754,"country":"United States","admin1":"Kansas"},{"name":"Wichita Falls","latitude":33.91373,"longitude":-98.49339,"country":"United States","admin1":"Texas"}]}' ;;
      lon*) echo '{"results":[{"name":"London","latitude":51.50853,"longitude":-0.12574,"country":"United Kingdom","admin1":"England"},{"name":"London","latitude":42.98339,"longitude":-81.23304,"country":"Canada","admin1":"Ontario"}]}' ;;
      many*) echo '{"results":[{"name":"Springfield","latitude":39.80,"longitude":-89.64,"country":"United States","admin1":"Illinois"},{"name":"Springfield","latitude":37.21,"longitude":-93.29,"country":"United States","admin1":"Missouri"},{"name":"Springfield","latitude":42.10,"longitude":-72.59,"country":"United States","admin1":"Massachusetts"},{"name":"Springfield","latitude":44.05,"longitude":-123.02,"country":"United States","admin1":"Oregon"},{"name":"Springfield","latitude":39.92,"longitude":-83.81,"country":"United States","admin1":"Ohio"},{"name":"Springfield","latitude":36.51,"longitude":-86.88,"country":"United States","admin1":"Tennessee"},{"name":"Springfield","latitude":38.79,"longitude":-77.19,"country":"United States","admin1":"Virginia"},{"name":"Springfield","latitude":43.30,"longitude":-72.48,"country":"United States","admin1":"Vermont"}]}' ;;
      slow*) sleep 2; echo '{"results":[{"name":"Slowtown","latitude":10,"longitude":20,"country":"Nowhere"}]}' ;;
      fail*) exit 1 ;;
      *) echo '{"generationtime_ms":0.07}' ;;
    esac ;;
  https://api.weather.gov/*)
    [ "${FAKE_OFFLINE:-0}" = 1 ] && exit 1
    case "${FAKE_ALERTS:-none}" in
      tornado) echo '{"features":[{"properties":{"event":"Wind Advisory","severity":"Minor","headline":"Wind Advisory issued until 6 PM CST"}},{"properties":{"event":"Tornado Watch","severity":"Severe","headline":"Tornado Watch in effect until 9 PM CST for Sedgwick County"}}]}' ;;
      long) echo '{"features":[{"properties":{"event":"Tornado Warning","severity":"Extreme","headline":"Tornado Warning issued December 15 at 3:41PM CST until 4:30PM CST by NWS Wichita KS for Sedgwick, Sumner, Harvey and Butler Counties in south central Kansas, including the cities of Wichita, Derby, Newton, El Dorado, Haysville, Park City and Valley Center"}},{"properties":{"event":"Severe Thunderstorm Watch","severity":"Severe","headline":"Severe Thunderstorm Watch in effect until 9 PM CST for the following areas in Kansas: Butler, Cowley, Harper, Harvey, Kingman, Reno, Sedgwick, Sumner"}},{"properties":{"event":"Wind Advisory","severity":"Minor","headline":"Wind Advisory issued until 6 PM CST"}}]}' ;;
      outside) exit 4 ;;
      *) echo '{"features":[]}' ;;
    esac ;;
  *) exit 1 ;;
esac
