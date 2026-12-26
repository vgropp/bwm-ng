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

#include "netstat.h"

#ifdef NETSTAT

/* position of the values in a line. there are many versions of netstat, so look at the header */
struct netstat_columns {
    int count; /* columns of the header */
    char has_address; /* the address might be empty, so count from the end of the line */
    int packets_in,errors_in,bytes_in,packets_out,errors_out,bytes_out; /* -1 if not there */
};

static void parse_header(char *line,struct netstat_columns *columns) {
    char *token;
    int i=0;
    columns->has_address=0;
    columns->packets_in=columns->errors_in=columns->bytes_in=-1;
    columns->packets_out=columns->errors_out=columns->bytes_out=-1;
    for (token=strtok(line," \t\n");token!=NULL;token=strtok(NULL," \t\n"),i++) {
        if (!strcmp(token,"Address")) columns->has_address=1;
        else if (!strcmp(token,"RX-OK") || !strcmp(token,"Ipkts")) columns->packets_in=i;
        else if (!strcmp(token,"RX-ERR") || !strcmp(token,"Ierrs") || !strcmp(token,"Ifail")) columns->errors_in=i;
        else if (!strcmp(token,"Ibytes")) columns->bytes_in=i;
        else if (!strcmp(token,"TX-OK") || !strcmp(token,"Opkts")) columns->packets_out=i;
        else if (!strcmp(token,"TX-ERR") || !strcmp(token,"Oerrs") || !strcmp(token,"Ofail")) columns->errors_out=i;
        else if (!strcmp(token,"Obytes")) columns->bytes_out=i;
    }
    columns->count=i;
}

/* a missing value or '-' is 0 */
static ullong get_column(char **tokens,int count,const struct netstat_columns *columns,int column) {
    if (column<0) return 0;
    if (columns->has_address) column+=count-columns->count;
    return (column>0 && column<count) ? strtoull(tokens[column],NULL,10) : 0;
}

/* returns the name of the iface or NULL if the line is empty. changes line */
static char *parse_line(char *line,const struct netstat_columns *columns,t_iface_speed_stats *stats) {
    char *tokens[MAX_LINE_BUFFER/2];
    int count=0;
    char *token;
    memset(stats,0,sizeof(t_iface_speed_stats));
    for (token=strtok(line," \t\n");token!=NULL;token=strtok(NULL," \t\n")) tokens[count++]=token;
    if (count==0) return NULL;
    stats->packets.in=get_column(tokens,count,columns,columns->packets_in);
    stats->errors.in=get_column(tokens,count,columns,columns->errors_in);
    stats->bytes.in=get_column(tokens,count,columns,columns->bytes_in);
    stats->packets.out=get_column(tokens,count,columns,columns->packets_out);
    stats->errors.out=get_column(tokens,count,columns,columns->errors_out);
    stats->bytes.out=get_column(tokens,count,columns,columns->bytes_out);
    return tokens[0];
}

/* a running netstat */
struct netstat {
    FILE *f;
    struct netstat_columns columns;
    char buffer[MAX_LINE_BUFFER];
    char last_name[MAX_LINE_BUFFER];
};

/* run netstat with a shell. the path is quoted, it could have spaces */
static FILE *run_netstat(const char *args) {
    const char *path=NETSTAT_FILE;
    /* the header would be translated on some systems */
    static const char env[]="LC_ALL=C '";
    FILE *f;
    char *cmd,*ptr;
    /* a quote needs 4 chars */
    if (!(cmd=(char *)malloc(sizeof(env)+strlen(path)*4+2+strlen(args)))) deinit(1,"mem alloc failed: %s\n",strerror(errno));
    strcpy(cmd,env);
    ptr=cmd+strlen(cmd);
    for (;*path!='\0';path++) {
        if (*path=='\'') {
            strcpy(ptr,"'\\''");
            ptr+=4;
        } else *ptr++=*path;
    }
    strcpy(ptr,"' ");
    strcat(ptr,args);
    f=popen(cmd,"r");
    free(cmd);
    return f;
}

/* start netstat and search the header, there might be a title before */
static void open_netstat(struct netstat *netstat,const char *args,char need_bytes) {
    const struct netstat_columns *columns=&netstat->columns;
    netstat->last_name[0]='\0';
    if (!(netstat->f=run_netstat(args))) deinit(1, "no input stream found: %s\n",strerror(errno));
    do {
        if (fgets(netstat->buffer,MAX_LINE_BUFFER,netstat->f)==NULL) deinit(1, "unknown format of netstat\n");
        parse_header(netstat->buffer,&netstat->columns);
    } while (need_bytes ? (columns->bytes_in<0 || columns->bytes_out<0) : (columns->packets_in<0 || columns->packets_out<0));
}

/* read the next iface, returns the name or NULL at the end */
static char *next_iface(struct netstat *netstat,t_iface_speed_stats *stats) {
    char *name;
    while (fgets(netstat->buffer,MAX_LINE_BUFFER,netstat->f)!=NULL && netstat->buffer[0]!='\n') {
        name=parse_line(netstat->buffer,&netstat->columns,stats);
        /* bsd has one line for each address, only use the first one */
        if (name==NULL || !strcmp(netstat->last_name,name)) continue;
        strcpy(netstat->last_name,name);
        return name;
    }
    return NULL;
}

#if NETSTAT_NETBSD
/* there is no option to get packets and bytes at once, so the packets are read first */
struct netstat_packets {
    char *name;
    t_iface_speed_stats stats;
    struct netstat_packets *next;
};

static struct netstat_packets *read_packets(void) {
    char *name;
    struct netstat netstat;
    struct netstat_packets *list=NULL,*item;
    t_iface_speed_stats stats;
    open_netstat(&netstat,"-i",0);
    while ((name=next_iface(&netstat,&stats))!=NULL) {
        item=(struct netstat_packets *)malloc(sizeof(struct netstat_packets));
        if (!item || !(item->name=strdup(name))) deinit(1,"mem alloc failed: %s\n",strerror(errno));
        item->stats=stats;
        item->next=list;
        list=item;
    }
    pclose(netstat.f);
    return list;
}

/* add the packets of this iface, returns 0 if there are none */
static char add_packets(const struct netstat_packets *list,const char *name,t_iface_speed_stats *stats) {
    for (;list!=NULL;list=list->next) {
        if (strcmp(list->name,name)) continue;
        stats->packets=list->stats.packets;
        stats->errors=list->stats.errors;
        return 1;
    }
    return 0;
}

static void free_packets(struct netstat_packets *list) {
    struct netstat_packets *item;
    while ((item=list)!=NULL) {
        list=item->next;
        free(item->name);
        free(item);
    }
}
#endif

/* do the actual work, get and print stats if verbose */
void get_iface_stats_netstat (char verbose) {
    int current_if_num=0,hidden_if=0;
    char *name;
    struct netstat netstat;
#if NETSTAT_NETBSD
    struct netstat_packets *packets=read_packets();
#endif
    t_iface_speed_stats stats; /* local struct, used to calc total values */
    t_iface_speed_stats tmp_if_stats;

    memset(&stats,0,(size_t)sizeof(t_iface_speed_stats)); /* init it */
    open_netstat(&netstat,
#if NETSTAT_BSD || NETSTAT_BSD_BYTES
#if NETSTAT_BSD_LINK
            "-iW -f link"
#else
            "-iW"
#endif
#if NETSTAT_BSD_BYTES
            " -b"
#endif
            ,0);
#elif NETSTAT_LINUX
            show_all_if ? "-ia" : "-i",0);
#elif NETSTAT_SOLARIS
            "-i -f inet -f inet6",0);
#else
            "-ib",1);
#endif
    /* loop and read each iface */
    while ((name=next_iface(&netstat,&tmp_if_stats))!=NULL) {
#if NETSTAT_NETBSD
        /* it is new since the packets were read. wait for the next time, else there would be a peak */
        if (!add_packets(packets,name,&tmp_if_stats)) continue;
#endif
        /* init new interfaces and add fetched data to old or new one */
        hidden_if = process_if_data (hidden_if, tmp_if_stats, &stats, name, current_if_num, verbose,
#if NETSTAT_BSD || NETSTAT_BSD_BYTES || NETSTAT_NETBSD
            (name[strlen(name)-1]!='*')
#else
            1
#endif
        );
        current_if_num++;
    }
    /* add to total stats and output current stats if verbose */
    finish_iface_stats (verbose, stats, hidden_if,current_if_num);
#if NETSTAT_NETBSD
    free_packets(packets);
#endif
    /* close input stream */
    pclose(netstat.f);
}
#endif
