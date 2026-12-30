#ifndef FM_DEBUG_XP5_SCRIPTS_H
#define FM_DEBUG_XP5_SCRIPTS_H
/* What the agent runs on the camera's Linux, whose sh is bash. Pushed inside
 * single quotes, so they hold none. */

/* Linux's answer to a command is waited for 1.6 s, and a command that is late may still go on, or
 * even begin, beside whatever comes next. So:
 * - /tmp/fm_join holds the number of the current join, and a greater one once that is over. What
 *   belongs to another join does nothing. The agent's numbers only go up.
 * - The kernel's lock on /tmp/fm_lock is held by whoever changes that number, ends a join or
 *   changes the firewall. A program started under it holds it too, so an iptables that outlives
 *   its script keeps the others out, and a lock never outlives the processes that hold it. */
#define FM_DEBUG_SCRIPT_LOCK "exec 9>/tmp/fm_lock;flock -n 9||{ echo STILL;exit;};"

/* FM_DEBUG_SCRIPT_DOWN takes every process with /tmp/fmd_ or /tmp/fmd. in its command line
 * for one of the join's, so only these have it. No process number is kept: by the time of
 * the end it may be another process's. */
/* $1 port, $2 the join's number. Join with /tmp/fmd.conf, take an address, open the port to its
 * own subnet. /tmp/fmd.txt ends with "UP address" or "FAIL step". Nothing is touched before the
 * join is known to be the current one; from then on the script is there for a pass to end. */
#define FM_DEBUG_SCRIPT_UP                                                                                            \
    "cd /tmp;C=\"wpa_cli -p /var/run/wpa_supplicant -i wlan0\";J=$2\n"                                                \
    "mine(){ flock 9&&[ \"$(cat fm_join)\" = \"$J\" ];}\n"                                                            \
    "( mine ) 9>fm_lock||exit\n"                                                                                      \
    "exec >fmd.txt\n"                                                                                                 \
    "mkdir -p /var/run/wpa_supplicant;rm -f fmd.ip /var/run/wpa_supplicant/wlan0;ifconfig wlan0 0.0.0.0 up\n"         \
    "/usr/sbin/wpa_supplicant -Dnl80211 -e/tmp/wpa_entropy -iwlan0 -c/tmp/fmd.conf -B||{ echo FAIL 1;exit;}\n"        \
    "i=0;while [ $i -lt 30 ];do $C status 2>/dev/null|grep -q ^wpa_state=COMPLETED&&break;sleep 1;i=$((i+1));done\n"  \
    "[ $i -lt 30 ]||{ echo FAIL 2;exit;}\n"                                                                           \
    "udhcpc -i wlan0 -n -t 8 -T 2 -x hostname:xh2-debug -s /tmp/fmd_ip.sh </dev/null >/dev/null 2>&1\n"               \
    "[ -s fmd.ip ]||{ echo FAIL 3;exit;}\n"                                                                           \
    "read A M <fmd.ip\n"                                                                                              \
    "( mine||exit;echo \"INPUT -i wlan0 -p tcp -s $A/$M --dport $1 -j ACCEPT\" >fmd.rule\n"                           \
    "iptables -I $(cat fmd.rule)||{ rm fmd.rule;exit 1;} ) 9>fm_lock||{ echo FAIL 4;exit;}\n"                         \
    "echo UP $A\n"

/* udhcpc's own calls. */
#define FM_DEBUG_SCRIPT_ADDRESS                                                                                       \
    "#!/bin/sh\n"                                                                                                     \
    "case \"$1\" in\n"                                                                                                \
    "bound|renew) ifconfig $interface $ip netmask ${subnet:-255.255.255.0};echo $ip ${subnet:-255.255.255.0} >/tmp/fmd.ip;;\n" \
    "deconfig) ifconfig $interface 0.0.0.0;;\n"                                                                       \
    "esac\n"

/* One pass at ending a join, repeated until it says "DOWN". It waits for nothing, and reads the
 * command lines without starting a program for each, so that it seldom is late.
 *
 * $1 is the signal: 9 once a stock feature has the radio, since then nothing here may touch the
 * interface, not even wpa_supplicant's own farewell. $2 is the join's number, $3 a greater one
 * that ends it. The join itself goes first, always by 9. `of PATTERN` lists its processes.
 * "DOWN" when there was nothing left to end, "RULE" while the firewall's rule is there, which
 * only status 1 of iptables denies, and "STILL" when something else has the lock. */
#define FM_DEBUG_SCRIPT_DOWN                                                                                          \
    FM_DEBUG_SCRIPT_LOCK "cd /tmp\n"                                                                                  \
    "[ \"$(cat fm_join)\" = \"$2\" ]||{ echo DOWN;exit;}\n"                                                           \
    "of(){ for p in /proc/[0-9]*;do while IFS= read -r -d \"\" a;do case $a in */tmp/fmd$1*)echo ${p##*/};break;;esac;" \
    "done <$p/cmdline;done;}\n"                                                                                       \
    "U=$(of _up)\n"                                                                                                   \
    "if [ -n \"$U\" ];then kill -9 $U\n"                                                                              \
    "elif [ -s fmd.rule ];then iptables -D $(cat fmd.rule);iptables -C $(cat fmd.rule);[ $? = 1 ]&&rm fmd.rule;fi\n"  \
    "L=$(of \"[._]\")\n"                                                                                              \
    "[ -n \"$L\" ]&&kill -$1 $L\n"                                                                                    \
    "rm -f fmd.conf fmd.ip fmd.txt\n"                                                                                 \
    "[ -s fmd.rule ]&&echo RULE;[ -n \"$U$L\" ]&&exit;[ -s fmd.rule ]||echo $3 >fm_join;echo DOWN\n"
#endif
