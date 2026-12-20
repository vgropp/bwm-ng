/******************************************************************************
 *  bwm-ng process data                                                       *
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

#include "global_vars.h"
#include "process.h"

short show_iface(char *instr, char *searchstr,char iface_is_up);
#if HAVE_GETTIMEOFDAY
static inline long tvdiff(struct timeval newer, struct timeval older);
float get_time_delay(int iface_num);
#endif
static inline ullong calc_new_values(ullong new, ullong old);
t_iface_speed_stats convert2calced_values(t_iface_speed_stats new, t_iface_speed_stats old);
t_iface_speed_stats convert2calced_disk_values(t_iface_speed_stats new, t_iface_speed_stats old);
static inline void save_sum(struct inout_long *stats,struct inout_long new_stats_values);
#if EXTENDED_STATS
static inline void sub_avg_values(struct inouttotal_double *values,struct inouttotal_double data);
static inline void add_avg_values(struct inouttotal_double *values,struct inouttotal_double data);
static inline void save_avg_values(struct inouttotal_double *values,struct inouttotal_double *data,struct inout_long calced_stats,float multiplier);
void save_avg(struct t_avg *avg,struct iface_speed_stats calced_stats,float multiplier);
static inline void save_max(struct inouttotal_double *stats,struct inout_long calced_stats,float multiplier);
#endif

/* returns the whether to show the iface or not
 * if is in list return 1, if list is prefaced with ! or 
 * name not found return 0 */
short show_iface(char *instr, char *searchstr,char iface_is_up) {
	int pos = 0,k,success_ret = 1;
	unsigned int i = 0;
    if (instr==NULL) return iface_is_up || (show_all_if==2);
    if (instr[0]=='%') {
        success_ret=!success_ret;
        i++;
    }
	k = strlen( searchstr );
	for (;i<=strlen(instr);i++) {
		switch ( instr[i] ) {
			case 0:
			case ',':
				if ( k == pos && ! strncasecmp( &instr[i] - pos, searchstr, pos ) ) {
					return success_ret || (iface_is_up && show_all_if);
                }
				pos = 0;
				break;
			default:
				pos++;
				break;
		}
    }
	return !success_ret || (iface_is_up && show_all_if) || (show_all_if==2);
}



#if HAVE_GETTIMEOFDAY
/* Returns: the time difference in milliseconds. */
static inline long tvdiff(struct timeval newer, struct timeval older) {
  return labs((newer.tv_sec-older.tv_sec)*1000+
    (newer.tv_usec-older.tv_usec)/1000);
}

/* returns the milliseconds since old stat */
float get_time_delay(int iface_num) {
    struct timeval now;
    float ret = 0.0f;
    gettimeofday(&now,NULL);
	long diff = tvdiff(now,if_stats[iface_num].time);
	if (diff > 0) {
	    ret=(float)1000/diff;
	}
    if_stats[iface_num].time.tv_sec=now.tv_sec;
    if_stats[iface_num].time.tv_usec=now.tv_usec;    
    return ret;
}
#endif

/* basically new-old, but handles "overflow" of source aswell */
static inline ullong calc_new_values(ullong new, ullong old) {
    ullong limit=(input_method & COUNTER32_INPUT) ? WRAP_32BIT : WRAP_AROUND;
    if (new>=old) return new-old;
    /* 64bit counters dont wrap in practice, so the counter was reset (iface recreated,
     * driver reloaded). with 32bit we cant tell a reset from a wrap, assume wrap */
    if (limit>WRAP_32BIT || old>limit) return 0;
    return limit-old+new+1;
}


/* calc actual new-old values */
t_iface_speed_stats convert2calced_values(t_iface_speed_stats new, t_iface_speed_stats old) {
    t_iface_speed_stats calced_stats;
    calced_stats.errors.in=calc_new_values(new.errors.in,old.errors.in);
    calced_stats.errors.out=calc_new_values(new.errors.out,old.errors.out);
    calced_stats.packets.out=calc_new_values(new.packets.out,old.packets.out);
    calced_stats.packets.in=calc_new_values(new.packets.in,old.packets.in);
    calced_stats.bytes.out=calc_new_values(new.bytes.out,old.bytes.out);
    calced_stats.bytes.in=calc_new_values(new.bytes.in,old.bytes.in);
    return calced_stats;
}

/* calc actual new-old values */
t_iface_speed_stats convert2calced_disk_values(t_iface_speed_stats new, t_iface_speed_stats old) {
	t_iface_speed_stats calced_stats=convert2calced_values(new,old);
	/* errors holds the merged requests on linux, there are no errors for disks */
	calced_stats.errors.in=0;
	calced_stats.errors.out=0;
	return calced_stats;
}



/* add current in and out bytes to totals struct */
static inline void save_sum(struct inout_long *stats,struct inout_long new_stats_values) {
    stats->in+=new_stats_values.in;
    stats->out+=new_stats_values.out;
}

#if EXTENDED_STATS
/* sub old values from cached for avg stats */
static inline void sub_avg_values(struct inouttotal_double *values,struct inouttotal_double data) {
    values->in-=data.in;
    values->out-=data.out;
    values->total-=data.total;
}

static inline void add_avg_values(struct inouttotal_double *values,struct inouttotal_double data) {
    values->in+=data.in;
    values->out+=data.out;
    values->total+=data.total;
}


/* put new-old bytes in inout_long struct into a inouttotal_double struct 
 * and add values to cached .value struct */
static inline void save_avg_values(struct inouttotal_double *values,struct inouttotal_double *data,struct inout_long calced_stats,float multiplier) {
    data->in=calced_stats.in*multiplier;
    data->out=calced_stats.out*multiplier;
    data->total=(calced_stats.in+calced_stats.out)*multiplier;
    add_avg_values(values,*data);
}


/* manages the list of values for avg
 * saves data in list
 * removes old entries
 * calculates the current value */
void save_avg(struct t_avg *avg,struct iface_speed_stats calced_stats,float multiplier) {
    struct double_list *list_p;
    if (avg->first==NULL) { /* first element */
        avg->first=avg->last=(struct double_list *)malloc(sizeof(struct double_list));
        /* init it to zero and NULL */
        memset(avg->first,0,sizeof(struct double_list)); 
        /* save data and add to cache */
        save_avg_values(&avg->item_sum.bytes,&avg->first->data.bytes,calced_stats.bytes,multiplier);
        save_avg_values(&avg->item_sum.errors,&avg->first->data.errors,calced_stats.errors,multiplier);
        save_avg_values(&avg->item_sum.packets,&avg->first->data.packets,calced_stats.packets,multiplier);
        avg->items=1;
    } else { /* we already have a list */
        avg->last->next=(struct double_list *)malloc(sizeof(struct double_list));
        memset(avg->last->next,0,sizeof(struct double_list));
        avg->last=avg->last->next;
        /* save data and add to cache */
        save_avg_values(&avg->item_sum.bytes,&avg->last->data.bytes,calced_stats.bytes,multiplier);
        save_avg_values(&avg->item_sum.errors,&avg->last->data.errors,calced_stats.errors,multiplier);
        save_avg_values(&avg->item_sum.packets,&avg->last->data.packets,calced_stats.packets,multiplier);
        avg->items++;
        /* remove only entries if at least two items added, 
         * else we might leave an empty list 
         * avg->first has to be != NULL at this point (if in 2nd line of this function) */
		  while (avg->first->next!=NULL && avg->items > avg_length/delay) {
            /* list is full, remove first entry */
            list_p=avg->first;
            avg->first=avg->first->next;
            /* sub values from cache */
            sub_avg_values(&avg->item_sum.bytes,list_p->data.bytes);
            sub_avg_values(&avg->item_sum.errors,list_p->data.errors);
            sub_avg_values(&avg->item_sum.packets,list_p->data.packets);
            free(list_p);
            avg->items--;
        }
    }
}

/* lookup old max values and save new if higher */
static inline void save_max(struct inouttotal_double *stats,struct inout_long calced_stats,float multiplier) {
    if (multiplier*calced_stats.in > stats->in)
        stats->in=multiplier*calced_stats.in;
    if (multiplier*calced_stats.out>stats->out)
        stats->out=multiplier*calced_stats.out;
    if (multiplier*(calced_stats.out+calced_stats.in)>stats->total)
        stats->total=multiplier*(calced_stats.in+calced_stats.out);
}
#endif

/* with a sort mode set, the rows to show are collected here and printed
 * after all ifaces are read */
struct sort_row {
    int iface; /* index in if_stats */
    int seq; /* order of the input */
    double value; /* higher ones first */
    t_iface_speed_stats stats;
    float multiplier;
};
static struct sort_row *sort_rows=NULL;
static int sort_rows_count=0,sort_rows_size=0;

/* position in the interface list, 0 is the last one. blacklists have no order */
static int list_pos(const char *name) {
    const char *ptr=iface_list;
    int len=strlen(name),pos=INT_MAX;
    if (ptr==NULL || ptr[0]=='%') return 0;
    while (1) {
        if (!strncasecmp(ptr,name,len) && (ptr[len]==',' || ptr[len]=='\0')) return pos;
        if (!(ptr=strchr(ptr,','))) return 0;
        ptr++;
        pos--;
    }
}

/* like strcmp, but numbers are compared by value, so eth2 is before eth10 */
static int name_cmp(const char *a,const char *b) {
    size_t len_a,len_b;
    int ret;
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            while (*a=='0') a++;
            while (*b=='0') b++;
            len_a=strspn(a,"0123456789");
            len_b=strspn(b,"0123456789");
            if (len_a!=len_b) return len_a<len_b ? -1 : 1;
            if ((ret=strncmp(a,b,len_a))) return ret;
            a+=len_a;
            b+=len_b;
        } else {
            if (*a!=*b) break;
            a++;
            b++;
        }
    }
    return (int)(unsigned char)*a-(int)(unsigned char)*b;
}

static int sort_row_cmp(const void *a,const void *b) {
    const struct sort_row *row_a=a,*row_b=b;
    int ret=0;
    if (sort_mode==SORT_NAME)
        ret=name_cmp(if_stats[row_a->iface].if_name,if_stats[row_b->iface].if_name);
    else if (row_a->value!=row_b->value)
        ret=row_a->value>row_b->value ? -1 : 1;
    return ret ? ret : row_a->seq-row_b->seq;
}

static void add_sort_row(int iface,t_iface_speed_stats stats,float multiplier) {
    struct sort_row *row;
    if (sort_rows_count==sort_rows_size) {
        row=(struct sort_row *)realloc(sort_rows,sizeof(struct sort_row)*(sort_rows_size+16));
        if (!row) deinit(1,"mem alloc failed: %s\n",strerror(errno));
        sort_rows=row;
        sort_rows_size+=16;
    }
    row=&sort_rows[sort_rows_count];
    row->iface=iface;
    row->seq=sort_rows_count++;
    row->stats=stats;
    row->multiplier=multiplier;
    switch (sort_mode) {
        case SORT_LIST:
            row->value=list_pos(if_stats[iface].if_name);
            break;
        case SORT_RX:
        case SORT_TX:
        case SORT_TOTAL:
            row->value=get_value(sort_mode-SORT_RX,stats,if_stats[iface],multiplier);
            break;
        default:
            row->value=0;
    }
}

static void print_sort_rows(void) {
    int i;
    struct sort_row *row;
    if (sort_rows_count>0) qsort(sort_rows,sort_rows_count,sizeof(struct sort_row),sort_row_cmp);
    for (i=0;i<sort_rows_count;i++) {
        row=&sort_rows[i];
        print_values(5+i,2,if_stats[row->iface].if_name,row->stats,row->multiplier,if_stats[row->iface]);
    }
    sort_rows_count=0;
}

/* free everything an iface holds, but not the struct itself */
static void free_iface(t_iface_stats *iface) {
#if EXTENDED_STATS
    struct double_list *list_p;
    while ((list_p=iface->avg.first)!=NULL) {
        iface->avg.first=list_p->next;
        free(list_p);
    }
#endif
    free(iface->if_name);
}

/* forget all ifaces and the total */
void free_iface_stats(void) {
    int i;
    for (i=0;i<if_count;i++) free_iface(&if_stats[i]);
    free(if_stats);
    if_stats=NULL;
    if_count=0;
    free(sort_rows);
    sort_rows=NULL;
    sort_rows_count=sort_rows_size=0;
    free_iface(&if_stats_total);
    memset(&if_stats_total,0,sizeof(t_iface_stats));
}

void clean_down_ifaces(void) {
#ifdef IOCTL
    int i,new_if_count=0;
    for (i=0;i<if_count;i++) {
        if (check_if_up(if_stats[i].if_name))
            if_stats[new_if_count++]=if_stats[i];
        else
            free_iface(&if_stats[i]);
    }
    if_count=new_if_count;
#endif
}


/* will be called by get_iface_stats for each interface
 * inserts and calcs current stats.
 * will call output (print_values) aswell if needed */
int process_if_data (int hidden_if, t_iface_speed_stats tmp_if_stats,t_iface_speed_stats *stats, char *name, int iface_number, char verbose, char iface_is_up) {
#if HAVE_GETTIMEOFDAY
    float multiplier;
#else
	float multiplier=(float)1000/delay;
#endif    
	int local_if_count;
    t_iface_speed_stats calced_stats;
    
    /* if_count starts at 1 for 1 interface, local_if_count starts at 0 */
    for (local_if_count=0;local_if_count<if_count;local_if_count++) {
        /* check if its the correct if */
        if (!strcmp(name,if_stats[local_if_count].if_name)) break;
    }
    if (local_if_count==if_count) {
        /* iface not found, seems like there is a new one! */
        if_count++;
        /* alloc and init */
        if_stats=(t_iface_stats*)realloc(if_stats,sizeof(t_iface_stats)*if_count);
        memset(&if_stats[local_if_count],0,(size_t)sizeof(t_iface_stats));
        /* copy the iface name or add a dummy one */
        if (name[0]!='\0')
            if_stats[if_count-1].if_name=(char*)strdup(name);
        else
            if_stats[if_count-1].if_name=(char*)strdup("unknown");
        /* set it to current value, so there is no peak at first announce */
        if_stats[local_if_count].data=tmp_if_stats;
    }
#if HAVE_GETTIMEOFDAY
    multiplier=(float)get_time_delay(local_if_count);
#endif
    /* calc new-old, so we have the new bytes,errors,packets */
	 if (net_input_method(input_method))
	    calced_stats=convert2calced_values(tmp_if_stats,if_stats[local_if_count].data);
	 else
		 calced_stats=convert2calced_disk_values(tmp_if_stats,if_stats[local_if_count].data);
#if EXTENDED_STATS    
    /* save new max values in both, calced (for output) and ifstats */
    save_max(&if_stats[local_if_count].max.bytes,calced_stats.bytes,multiplier);
    save_max(&if_stats[local_if_count].max.errors,calced_stats.errors,multiplier);
    save_max(&if_stats[local_if_count].max.packets,calced_stats.packets,multiplier);
    /* save sum now aswell */
    save_sum(&if_stats[local_if_count].sum.bytes,calced_stats.bytes);
    save_sum(&if_stats[local_if_count].sum.packets,calced_stats.packets);
    save_sum(&if_stats[local_if_count].sum.errors,calced_stats.errors);
    /* fill avg struct if there is old data */
    save_avg(&if_stats[local_if_count].avg,calced_stats,multiplier); 
#endif    
    if (verbose) { /* any output at all? */
        /* cycle: show all interfaces, only those which are up, only up and not hidden */
        if (show_iface(iface_list,name,iface_is_up)) {/* is it up or do we show all ifaces? */
            if (sort_mode==SORT_NONE)
                print_values(5+iface_number-hidden_if,2,name,calced_stats,multiplier,if_stats[local_if_count]);
            else
                add_sort_row(local_if_count,calced_stats,multiplier);
		} else
            hidden_if++; /* increase the opt cause we dont show this if */
    }
    /* save current stats for the next run */
    if_stats[local_if_count].data=tmp_if_stats;
    /* add new-old to total, so ifaces which come, go or get hidden dont cause peaks */
    if (sumhidden || show_iface(iface_list,name,iface_is_up)) {
        save_sum(&stats->bytes,calced_stats.bytes);
        save_sum(&stats->packets,calced_stats.packets);
        save_sum(&stats->errors,calced_stats.errors);
    } 
	return hidden_if;
}	

/* handles and calls output totals of all interfaces */
void finish_iface_stats (char verbose, t_iface_speed_stats stats, int hidden_if, int iface_number) {
    int i;
    int total_row=6+iface_number-hidden_if;
#if HAVE_GETTIMEOFDAY
    struct timeval now;
    float multiplier=0.0f;
    gettimeofday(&now,NULL);
	long diff = tvdiff(now,if_stats_total.time);
	if (diff > 0) {
	    multiplier=(float)1000/tvdiff(now,if_stats_total.time);
	}
    if_stats_total.time.tv_sec=now.tv_sec;
    if_stats_total.time.tv_usec=now.tv_usec;
#else
	float multiplier=(float)1000/delay;
#endif   
#if EXTENDED_STATS    
    /* save new max values in both, calced (for output) and final stats */
    save_max(&if_stats_total.max.bytes,stats.bytes,multiplier);
    save_max(&if_stats_total.max.errors,stats.errors,multiplier);
    save_max(&if_stats_total.max.packets,stats.packets,multiplier);
    save_sum(&if_stats_total.sum.bytes,stats.bytes);
    save_sum(&if_stats_total.sum.packets,stats.packets);
    save_sum(&if_stats_total.sum.errors,stats.errors);
    save_avg(&if_stats_total.avg,stats,multiplier);
#endif
    if (verbose) {
        print_sort_rows();
        /* output total ifaces stats */
#ifdef HAVE_CURSES		
        if (output_method==CURSES_OUT) {
            /* always show the total, even if there are too many ifaces for the window */
            if (total_row>=LINES) total_row=LINES-1;
            mvwprintw(stdscr,total_row-1,2,"------------------------------------------------------------------------------");
        } else
#endif			
			if (output_method==PLAIN_OUT || output_method==PLAIN_OUT_ONCE)
				printf("%s------------------------------------------------------------------------------\n",output_method==PLAIN_OUT ? " " : "");
        print_values(total_row,2,"total",stats,multiplier,if_stats_total);
    }
	if (output_method==PLAIN_OUT)
		for (i=0;i<if_count-iface_number;i++) printf("%70s\n"," "); /* clear unused lines */
	return;
}

