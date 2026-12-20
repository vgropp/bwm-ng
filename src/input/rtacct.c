/******************************************************************************
 *  bwm-ng parsing and retrieve stuff                                         *
 *                                                                            *
 *  for more info read README.                                                *
 *                                                                            *
 *  This program is free software; you can redistribute it and/or modify      *
 *  it under the terms of the GNU General Public License as published by      *
 *  the Free Software Foundation; either version 2 of the License, or         *
 *  (at your option) any later version.                                       *
 *                                                                            *
 *  This program is distributed in the hope that it will be useful,           *
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of            *
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the             *
 *  GNU General Public License for more details.                              *
 *                                                                            *
 *  You should have received a copy of the GNU General Public License         *
 *  along with this program; if not, write to the Free Software               *
 *  Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA *
 *                                                                            *
 *****************************************************************************/

#include "rtacct.h"

#ifdef RTACCT
/* the kernel has always 256 realms */
#define REALMS 256

/* struct ip_rt_acct of the kernel, /proc/net/rt_acct is an array of it */
struct realm_stats {
	unsigned int o_bytes;
	unsigned int o_packets;
	unsigned int i_bytes;
	unsigned int i_packets;
};

static char realm_names[REALMS][32];

/* read the names iproute2 uses, all others are called realm<number> */
static void read_realm_names(void) {
	FILE *f;
	char buffer[MAX_LINE_BUFFER],name[32];
	int i;

	for (i=0;i<REALMS;i++) snprintf(realm_names[i],sizeof(realm_names[i]),"realm%i",i);
	if (!(f=fopen("/etc/iproute2/rt_realms","r")) && !(f=fopen("/usr/share/iproute2/rt_realms","r")))
		return;
	while (fgets(buffer,MAX_LINE_BUFFER,f)!=NULL) {
		/* comments dont start with a number, so they are skipped too */
		if (sscanf(buffer,"%i %31s",&i,name)==2 && i>=0 && i<REALMS)
			strcpy(realm_names[i],name);
	}
	fclose(f);
}

/* do the actual work, get and print stats if verbose */
void get_iface_stats_rtacct (char verbose) {
	FILE *f;
	struct realm_stats realms[REALMS];
	size_t count;
	int i,hidden_if=0;
	char used;
	t_iface_speed_stats stats; /* local struct, used to calc total values */
	t_iface_speed_stats tmp_if_stats;

	if (realm_names[0][0]=='\0') read_realm_names();
	memset(&stats,0,sizeof(stats)); /* init it */
	memset(&tmp_if_stats,0,sizeof(tmp_if_stats)); /* there are no errors */
	if (!(f=fopen(RTACCT_FILE,"rb")))
		deinit(1, "open of %s failed: %s\n",RTACCT_FILE,strerror(errno));
	count=fread(realms,sizeof(struct realm_stats),REALMS,f);
	fclose(f);
	if (count!=REALMS) deinit(1, "wrong format of %s\n",RTACCT_FILE);

	for (i=0;i<REALMS;i++) {
		/* unused realms are handled like ifaces which are down */
		used=(realms[i].i_packets != 0 || realms[i].o_packets != 0);
		if (!used && !show_iface(iface_list,realm_names[i],0)) {
			/* most are unused, dont waste memory for them */
			hidden_if++;
			continue;
		}
		tmp_if_stats.bytes.in=realms[i].i_bytes;
		tmp_if_stats.bytes.out=realms[i].o_bytes;
		tmp_if_stats.packets.in=realms[i].i_packets;
		tmp_if_stats.packets.out=realms[i].o_packets;
		hidden_if = process_if_data (hidden_if, tmp_if_stats, &stats, realm_names[i], i, verbose, used);
	}
	/* add to total stats and output current stats if verbose */
	finish_iface_stats (verbose, stats, hidden_if, REALMS);
}
#endif
