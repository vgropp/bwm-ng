/******************************************************************************
 *  bwm-ng output                                                             *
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
#include "output.h"

inline static const char *output_type2str(void);
static inline const char *sort_mode2str(void);
static inline char show_packets(void);
static inline const char *input2str(void);
static inline const char *show_all_if2str(void);
static inline ullong direction2value(char mode,struct inout_long stats);
#if EXTENDED_STATS
static inline double direction_max2value(char mode,struct inouttotal_double stats,int items);
#endif
static inline char *dyn_byte_value2str(double value,char *str,int buf_size);
char *values2str(char mode,t_iface_speed_stats stats,t_iface_stats full_stats,float multiplier,char *str,int buf_size);

inline static const char *output_type2str(void) {
#if EXTENDED_STATS
    static char str[25];
#endif
    switch (output_type) {
        case RATE_OUT:
            return "rate";
            break;
#if EXTENDED_STATS            
        case MAX_OUT:
            return "max";
            break;
        case SUM_OUT:
            return "sum";
            break;
        case AVG_OUT:
            snprintf(str,24,"avg (%is)",(int)avg_length/1000);
            return str;
            break;
#endif            
    }
    return "";
}


static inline const char *sort_mode2str(void) {
    switch (sort_mode) {
        case SORT_LIST:
            return " sort: list";
        case SORT_NAME:
            return " sort: name";
        case SORT_RX:
            return " sort: rx";
        case SORT_TX:
            return " sort: tx";
        case SORT_TOTAL:
            return " sort: total";
    }
    return "";
}

/* linux netstat has no bytes, show always packets */
static inline char show_packets(void) {
#if !NETSTAT_BSD_BYTES && !NETSTAT_NETBSD && NETSTAT
    if (input_method==NETSTAT_IN) return 1;
#endif
    return output_unit==PACKETS_OUT;
}

static inline const char *input2str(void) {
    switch (input_method) {
#ifdef SYSCTL
        case SYSCTL_IN:
            return "sysctl";
            break;
#endif
#if SYSCTLDISK_IN
			case SYSCTLDISK_IN:
				return "sysctldisk";
				break;
#endif				
#ifdef NETSTAT
        case NETSTAT_IN:
            return "netstat -i";
            break;
#endif
#ifdef LIBSTATGRAB
        case LIBSTAT_IN:
            return "libstatnet";
            break;
			case LIBSTATDISK_IN:
				return "libstatdisk";
				break;
#endif
#ifdef GETIFADDRS
        case GETIFADDRS_IN:
            return "getifaddrs";
            break;
#endif
#if DEVSTAT_IN
		  case DEVSTAT_IN:
				return "devstat";
				break;
#endif
#ifdef PROC_NET_DEV
        case PROC_IN:
            return "/proc/net/dev";
            break;
#endif
#if HAVE_LIBKSTAT
        case KSTAT_IN:
            return "kstat";
            break;
		  case KSTATDISK_IN:
				return "kstatdisk";
				break;
#endif
#ifdef RTACCT
        case RTACCT_IN:
            return "route realms";
            break;
#endif
#if IOSERVICE_IN
		  case IOSERVICE_IN:
				return "ioservice disk IO";
				break;
#endif
#ifdef PROC_DISKSTATS
		  case DISKLINUX_IN:
				return "disk IO";
				break;
#endif
    }
    return "";
}

static inline const char *show_all_if2str(void) {
    switch (show_all_if) {
        case 1:
				return " (all)";
            break;
        case 2:
				if (net_input_method(input_method))
	            return " (all and down)";
				else
					return " (all)";
            break;
    }
    return "";
}



#ifdef HAVE_CURSES
/* print the scale of curses2 */
static void print_scale(void) {
	unsigned int row;
	unsigned int top=max_bandwidth ? max_bandwidth : max_rt;
	float step=max_bandwidth ? (float)(max_bandwidth-min_bandwidth)/32 : scale;
	for (row=0;row<=31;row++) {
		if (top>=1024)
			mvwprintw(stdscr,row+3,34+cols-48,"%2.2fM|",(top-row*step)/1024);
		else
			mvwprintw(stdscr,row+3,34+cols-48,"%4.0fk|",top-row*step);
	}
}

/* number of rows to fill, value is in KB/s */
static unsigned int scale_rows(unsigned int value) {
	if (max_bandwidth) {
		if (value<=min_bandwidth) return 0;
		if (value>=max_bandwidth) return 32;
		return (unsigned int)(((ullong)(value-min_bandwidth)*32-1)/(max_bandwidth-min_bandwidth)+1);
	}
	if (value==0) return 0;
	if (value<max_rt-31*scale) return 1;
	return (value-(max_rt-31*scale))/scale+2;
}
#endif

int print_header(int option) {
#if HTML
    FILE *tmp_out_file;
#endif
#ifdef HAVE_CURSES
    unsigned int row=0;
    unsigned int col=0;
    unsigned int width=0;
#endif
	switch (output_method) {
#ifdef HAVE_CURSES
		case CURSES_OUT:
	        erase();
		    mvwprintw(stdscr,1,2,"bwm-ng v" VERSION" (probing every %2.3fs), press 'h' for help",(float)delay/1000);
            mvwprintw(stdscr,2,2,"input: %s type: %s",input2str(),output_type2str());
            wprintw(stdscr,"%s%s",show_all_if2str(),sort_mode2str());
	        mvwprintw(stdscr,3,2,"%c         iface                   Rx                   Tx                Total",(char)IDLE_CHARS[option]);
	        /* go to next char for next run */
	        option++;
			if (option>3) option=0;
	        mvwprintw(stdscr,4,2,"==============================================================================");
			break;
		case CURSES2_OUT:
			erase();
			if (cols<48 || rows<45) 
				mvwprintw(stdscr,1,2,"window size too small.\n  it has to be at least 48x45.");
			else {
				width=(cols-3-16-4)/3;
				mvwprintw(stdscr,1,2,"+---{ bwm-ng v" VERSION" }");
				for (col=17+sizeof(VERSION);cols >= 0 && col<(unsigned int)(32+cols-48);col++) 
					mvwprintw(stdscr,1,col,"-");
				mvwprintw(stdscr,1,32+cols-48,"+- -- - -- -->");
				mvwprintw(stdscr,2,2,"|"), mvwprintw(stdscr,2,32+cols-48,"|------.");
				for (col=0;col<width-2;col++) { 
					mvwaddch(stdscr,2,col+6,ACS_HLINE); 
					attron(COLOR_PAIR(1));mvwprintw(stdscr,35,col+6," ");attroff(COLOR_PAIR(1));
					mvwaddch(stdscr,2,2*width+6+col,ACS_HLINE); 
					attron(COLOR_PAIR(2));mvwprintw(stdscr,35,2*width+6+col," ");attroff(COLOR_PAIR(2));
				};
				for (row=3;row<=36;row++) { 
					mvwprintw(stdscr,row,2,"|"); 
					mvwprintw(stdscr,row,32+cols-48,"|"); 
				}
				mvwprintw(stdscr,34,33+cols-48,"<"); mvwprintw(stdscr,35,33+cols-48,"------'");
				mvwprintw(stdscr,36,((width-8)/2)+5,"%c%c%cRx%c%c%c",
						IDLE_CHARS2[option+2],
						IDLE_CHARS2[option+1],
						IDLE_CHARS2[option],
						IDLE_CHARS2[9-option],
						IDLE_CHARS2[8-option],
						IDLE_CHARS2[7-option]);
				mvwprintw(stdscr,36,((width-8)/2)+5+2*width,"%c%c%cTx%c%c%c",
						IDLE_CHARS2[9-option],
						IDLE_CHARS2[8-option],
						IDLE_CHARS2[7-option],
						IDLE_CHARS2[option+2],
						IDLE_CHARS2[option+1],
						IDLE_CHARS2[option]);


				mvwprintw(stdscr,37,2,"+"); mvwprintw(stdscr,37,32+cols-48,"+");
				for (col=3;cols >= 0 && col<(unsigned int)(32+cols-48);col++) 
					mvwprintw(stdscr,37,col,"-");

				mvwprintw(stdscr,38,2,"`+--> %c probing every: %2.3fs",(char)IDLE_CHARS[option],(float)delay/1000);
				mvwprintw(stdscr,39,2," +-----> interface: wait...   ");
				mvwprintw(stdscr,40,2," +--------> type: %s",output_type2str());
				mvwprintw(stdscr,41,2," `-----------> input: %s",input2str());
				scale=max_rt/32;
				print_scale();
			};
			/* go to next char for next run */
			option++;
			if (option>3) option=0;
			break;
#endif
#ifdef HTML
		case HTML_OUT:
            tmp_out_file=out_file==NULL ? stdout : out_file;
			if (html_header) {
		        fprintf(tmp_out_file,"<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\">\n<html>\n<head>\n");
		        fprintf(tmp_out_file,"<meta http-equiv=\"Content-Type\" content=\"text/html; charset=iso-8859-1\">\n");
		        fprintf(tmp_out_file,"<META HTTP-EQUIV=Refresh CONTENT=\"%i\">\n",html_refresh);
		        fprintf(tmp_out_file,"<link rel=\"stylesheet\" href=\"bwm-ng.css\" type=\"text/css\" media=\"screen,projection,print\">\n");
		        fprintf(tmp_out_file,"<title>bwm-ng stats</title>\n</head>\n<body>\n");
			}
	        fprintf(tmp_out_file,"<div class=\"bwm-ng-header\">bwm-ng v" VERSION " (refresh %is); input: ",html_refresh);
            fprintf(tmp_out_file,"%s", input2str());
            fprintf(tmp_out_file,"%s", show_all_if2str());
#if EXTENDED_STATS
            if (output_type==SUM_OUT) fprintf(tmp_out_file,"<br>Started: %s", start_time);
#endif
	        fprintf(tmp_out_file,"</div><table class=\"bwm-ng-output\">");
			fprintf(tmp_out_file,"<tr class=\"bwm-ng-head\"><td class=\"bwm-ng-name\">Interface</td><td>Rx</td><td>Tx</td><td>Total</td></tr>");
			break;
#endif			
		case PLAIN_OUT_ONCE:
		case PLAIN_OUT:
			if (output_method==PLAIN_OUT && ansi_output) printf("\033[1;2H");

	        printf("bwm-ng v" VERSION " (delay %2.3fs); ", (float)delay/1000);
#if EXTENDED_STATS
			if (output_method==PLAIN_OUT && output_type==SUM_OUT) printf("started: %s; ", start_time);
#endif
            if (output_method==PLAIN_OUT) printf(ansi_output ? "\033[2;2H" : "\n");
            printf("input: %s%s", input2str(), show_all_if2str());
            if (output_method==PLAIN_OUT) printf("; press 'ctrl-c' to end this\n");
			if (output_method==PLAIN_OUT) {
				if (ansi_output)
					printf("\033[3;2H");
				printf("%c",(char)IDLE_CHARS[option]); 
			} else printf(" ");
			printf("         iface                    Rx                   Tx               Total\n");
			if (output_method==PLAIN_OUT && ansi_output) printf("\033[4;2H");
	        printf("==============================================================================\n");
			/* go to next char for next run */
			option++;
			if (option>3) option=0;
			break;
	}
	return option;
}


static inline ullong direction2value(char mode,struct inout_long stats) {
    switch (mode) {
        case 0:
            return stats.in;
        case 1:
            return stats.out;
        case 2: 
            return stats.in+stats.out;
    }
    return 0;
}

#if EXTENDED_STATS
static inline double direction_max2value(char mode,struct inouttotal_double stats,int items) {
    switch (mode) {
        case 0:
            return (double)(stats.in/items);
        case 1:
            return (double)(stats.out/items);
        case 2:
            return (double)(stats.total/items);
    }
    return 0;
}
#endif

static inline char *dyn_byte_value2str(double value,char *str,int buf_size) {
    if (dynamic) {
        if (value<1024)
            snprintf(str,buf_size,"%15.2f  ",value);
        else
            if (value<1048576)
                snprintf(str,buf_size,"%15.2f K",value/1024);
            else
                if (value<1073741824)
                    snprintf(str,buf_size,"%15.2f M",value/1048576);
                else
                    snprintf(str,buf_size,"%15.2f G",value/1073741824);
    } else {
        snprintf(str,buf_size,"%15.2f K",value/1024);
    }
    return str;
}

static inline char *dyn_bit_value2str(double value,char *str,int buf_size) {
    if (dynamic) {
        if (value<1000)
            snprintf(str,buf_size,"%15.2f  ",value);
        else
            if (value<1000000)
                snprintf(str,buf_size,"%15.2f k",value/1000);
            else
                if (value<1000000000)
                    snprintf(str,buf_size,"%15.2f M",value/1000000);
                else
                    snprintf(str,buf_size,"%15.2f G",value/1000000000);
    } else {
        snprintf(str,buf_size,"%15.2f k",value/1000);
    }
    return str;
}

/* the value to show, depends on the selected unit and type. mode is 0 for in, 1 for out, 2 for total */
double get_value(char mode,t_iface_speed_stats stats,t_iface_stats full_stats,float multiplier) {
    struct inout_long *rate=&stats.bytes;
#if EXTENDED_STATS
    struct inout_long *sum=&full_stats.sum.bytes;
    struct inouttotal_double *max=&full_stats.max.bytes;
    struct inouttotal_double *avg=&full_stats.avg.item_sum.bytes;
#endif
    if (show_packets()) {
        rate=&stats.packets;
#if EXTENDED_STATS
        sum=&full_stats.sum.packets;
        max=&full_stats.max.packets;
        avg=&full_stats.avg.item_sum.packets;
#endif
    } else if (output_unit==ERRORS_OUT) {
        rate=&stats.errors;
#if EXTENDED_STATS
        sum=&full_stats.sum.errors;
        max=&full_stats.max.errors;
        avg=&full_stats.avg.item_sum.errors;
#endif
    }
    switch (output_type) {
        case RATE_OUT:
            return (double)(direction2value(mode,*rate)*multiplier);
#if EXTENDED_STATS
        case SUM_OUT:
            return direction2value(mode,*sum);
        case MAX_OUT:
            return direction_max2value(mode,*max,1);
        case AVG_OUT:
            return direction_max2value(mode,*avg,full_stats.avg.items);
#endif
    }
    return 0;
}

char *values2str(char mode,t_iface_speed_stats stats,t_iface_stats full_stats,float multiplier,char *str,int buf_size) {
    char speed[3];
    char str_buf[50];
    double value=get_value(mode,stats,full_stats,multiplier);
    if (output_type==RATE_OUT 
#if EXTENDED_STATS
            || output_type==MAX_OUT || output_type==AVG_OUT
#endif
            ) 
	 {
        strlcpy(speed,"/s",3);
	 } else {
        strlcpy(speed,"  ",3);
	 }
    if (show_packets())
        snprintf(str,buf_size,"%16.2f %c%s",value,net_input_method(input_method) ? 'P' : '#',speed);
    else if (output_unit==ERRORS_OUT)
        snprintf(str,buf_size,"%16.2f E%s",value,speed);
    else if (output_unit==BITS_OUT)
        snprintf(str,buf_size,"%sb%s",dyn_bit_value2str(value*8,str_buf,sizeof(str_buf)),speed);
    else
        snprintf(str,buf_size,"%sB%s",dyn_byte_value2str(value,str_buf,sizeof(str_buf)),speed);
    return str;
}

#ifdef JSON
/* print a quoted string, invalid utf8 is replaced, as json has to be utf8 */
static void print_json_string(FILE *f,const char *str) {
    const unsigned char *c=(const unsigned char *)str;
    int i,len;
    fputc('"',f);
    while (*c) {
        len=1;
        if (*c>=0xf0 && *c<0xf5) len=4;
        else if (*c>=0xe0 && *c<0xf0) len=3;
        else if (*c>=0xc2 && *c<0xe0) len=2;
        for (i=1;i<len && (c[i] & 0xc0)==0x80;i++);
        /* too long encodings, surrogates and above U+10FFFF are invalid too */
        if (i==len && ((*c==0xe0 && c[1]<0xa0) || (*c==0xed && c[1]>0x9f) ||
                (*c==0xf0 && c[1]<0x90) || (*c==0xf4 && c[1]>0x8f))) i=0;
        if (i<len || (len==1 && *c>=0x80)) {
            fprintf(f,"\\ufffd");
            len=1;
        } else if (*c<0x20)
            fprintf(f,"\\u%04x",*c);
        else {
            if (*c=='"' || *c=='\\') fputc('\\',f);
            fwrite(c,1,len,f);
        }
        c+=len;
    }
    fputc('"',f);
}

/* print in, out and total of bytes, packets or errors */
static void print_json_unit(FILE *f,const char *unit,double in,double out,double total) {
    fprintf(f,",\"%s\":{\"in\":%.2f,\"out\":%.2f,\"total\":%.2f}",unit,in,out,total);
}

static void print_json_rate(FILE *f,const char *unit,struct inout_long stats,float multiplier) {
    print_json_unit(f,unit,(double)stats.in*multiplier,(double)stats.out*multiplier,(double)(stats.in+stats.out)*multiplier);
}

#if EXTENDED_STATS
static void print_json_sum(FILE *f,const char *unit,struct inout_long stats) {
    fprintf(f,",\"%s\":{\"in\":%llu,\"out\":%llu,\"total\":%llu}",unit,stats.in,stats.out,stats.in+stats.out);
}

/* for max and avg */
static void print_json_double(FILE *f,const char *unit,struct inouttotal_double stats,int items) {
    print_json_unit(f,unit,direction_max2value(0,stats,items),direction_max2value(1,stats,items),direction_max2value(2,stats,items));
}

static void print_json_doubles(FILE *f,char has_bytes,t_double_types stats,int items) {
    if (has_bytes) print_json_double(f,"bytes",stats.bytes,items);
    print_json_double(f,"packets",stats.packets,items);
    print_json_double(f,"errors",stats.errors,items);
}
#endif

/* one object per line */
static void print_json(const char *if_name,t_iface_speed_stats stats,float multiplier,t_iface_stats full_stats) {
    FILE *f=out_file==NULL ? stdout : out_file;
    struct timeval now;
    char has_bytes=1;
#if !NETSTAT_BSD_BYTES && !NETSTAT_NETBSD && NETSTAT
    if (input_method==NETSTAT_IN) has_bytes=0;
#endif
    gettimeofday(&now, NULL);
    fprintf(f,"{\"timestamp\":%1.6f,\"interface\":",(double)now.tv_sec+(double)now.tv_usec/1000000.0);
    print_json_string(f,if_name);
    switch (output_type) {
        case RATE_OUT:
            fprintf(f,",\"type\":\"rate\"");
            if (has_bytes) print_json_rate(f,"bytes",stats.bytes,multiplier);
            print_json_rate(f,"packets",stats.packets,multiplier);
            print_json_rate(f,"errors",stats.errors,multiplier);
            break;
#if EXTENDED_STATS
        case SUM_OUT:
            fprintf(f,",\"type\":\"sum\"");
            if (has_bytes) print_json_sum(f,"bytes",full_stats.sum.bytes);
            print_json_sum(f,"packets",full_stats.sum.packets);
            print_json_sum(f,"errors",full_stats.sum.errors);
            break;
        case MAX_OUT:
            fprintf(f,",\"type\":\"max\"");
            print_json_doubles(f,has_bytes,full_stats.max,1);
            break;
        case AVG_OUT:
            fprintf(f,",\"type\":\"avg\"");
            print_json_doubles(f,has_bytes,full_stats.avg.item_sum,full_stats.avg.items);
            break;
#endif
    }
    fprintf(f,"}\n");
    fflush(f);
}
#endif

/* names are not under our control, dont let them send control codes to the terminal */
static const char *printable_name(const char *name) {
    static char str[256];
    size_t i;
    for (i=0;i<sizeof(str)-1 && name[i]!='\0';i++)
        str[i]=((unsigned char)name[i]<0x20 || name[i]==0x7f) ? '?' : name[i];
    str[i]='\0';
    return str;
}

#ifdef HTML
/* print a string right aligned like %15s, but escape everything special for html */
static void print_html_string(FILE *f,const char *str) {
    int len=strlen(str);
    if (len<15) fprintf(f,"%*s",15-len,"");
    for (;*str;str++) {
        switch (*str) {
            case '&': fputs("&amp;",f); break;
            case '<': fputs("&lt;",f); break;
            case '>': fputs("&gt;",f); break;
            case '"': fputs("&quot;",f); break;
            default: fputc(*str,f);
        }
    }
}
#endif

#ifdef HAVE_CURSES
/* bytes to KB for the bars of curses2, limited to what fits into an int */
static unsigned int bytes2kb(double value) {
    value/=1024;
    if (!(value>0)) return 0;
    return value<INT_MAX ? (unsigned int)value : INT_MAX;
}
#endif

/* do the actual output */
void print_values(unsigned int y,unsigned int x,const char *if_name,t_iface_speed_stats stats,float multiplier,t_iface_stats full_stats) {
   char buffer[50];
#if CSV
   struct timeval now;
   t_iface_speed_stats *stats_csv = NULL;
#endif
#if CSV || HTML
	FILE *tmp_out_file;
#endif
#ifdef HAVE_CURSES
	unsigned int row=0;
	unsigned int col=0;
	unsigned int width=0;
	unsigned int i=0, j=0;
	char adjust=0;
#endif
#ifdef JSON
    /* json has its own escaping */
    if (output_method!=JSON_OUT)
#endif
    if_name=printable_name(if_name);
    switch (output_method) {
#ifdef HAVE_CURSES		
        case CURSES_OUT:
            /* no space left, else the values would end up in the last line */
            if (y>=(unsigned int)LINES) break;
            mvwprintw(stdscr,y,x,"%15s:",if_name); /* output the name */
#if HAVE_WATTRON            
            if (stats.errors.in && output_unit!=ERRORS_OUT) wattron(stdscr, A_REVERSE);
#endif            
            wprintw(stdscr,"%s",values2str(0,stats,full_stats,multiplier,buffer,49));
#if HAVE_WATTRON            
            if (stats.errors.in && output_unit!=ERRORS_OUT) wattroff(stdscr, A_REVERSE);
#endif            
            wprintw(stdscr," ");
#if HAVE_WATTRON            
            if (stats.errors.out && output_unit!=ERRORS_OUT) wattron(stdscr, A_REVERSE);
#endif            
            wprintw(stdscr,"%s",values2str(1,stats,full_stats,multiplier,buffer,49));
#if HAVE_WATTRON            
            if (stats.errors.out && output_unit!=ERRORS_OUT) wattroff(stdscr, A_REVERSE);
#endif            
            wprintw(stdscr," ");
#if HAVE_WATTRON            
            if ((stats.errors.out || stats.errors.in) && output_unit!=ERRORS_OUT) wattron(stdscr, A_REVERSE);
#endif            
            wprintw(stdscr,"%s",values2str(2,stats,full_stats,multiplier,buffer,49));
#if HAVE_WATTRON            
            if ((stats.errors.out || stats.errors.in) && output_unit!=ERRORS_OUT) wattroff(stdscr, A_REVERSE);
#endif            
            break;
        case CURSES2_OUT:
	  if (cols<48 || rows<45) mvwprintw(stdscr,1,2,"window size too small.\n  it has to be at least 48x45.");
	  else {
	    if (show_only_if+5==y) { /* show only one interface at a time */
	      width=(cols-3-16-4)/3;
	      mvwprintw(stdscr,39,2," +-----> interface: %s        ",if_name); /* output the name */
	      switch (output_type) {
	      case RATE_OUT:
		i=bytes2kb((double)stats.bytes.in*multiplier); /* incoming */
		j=bytes2kb((double)stats.bytes.out*multiplier); /* outgoing */
		break;
#ifdef EXTENDED_STATS
	      case MAX_OUT:
		i=bytes2kb(full_stats.max.bytes.in);
		j=bytes2kb(full_stats.max.bytes.out);
		break;
	      case SUM_OUT:
		i=bytes2kb(full_stats.sum.bytes.in);
		j=bytes2kb(full_stats.sum.bytes.out);
		break;
	      case AVG_OUT:
		i=bytes2kb(full_stats.avg.item_sum.bytes.in/full_stats.avg.items);
		j=bytes2kb(full_stats.avg.item_sum.bytes.out/full_stats.avg.items);
		break;
#endif
	      };
	      /* adjust scale, if it is not fixed */
	      if (!max_bandwidth) {
	        if (i>max_rt || j>max_rt) {
		  adjust=1;
		  if (i>j) max_rt=i; else max_rt=j;
	        } else if (i<=max_rt-24*scale && j<=max_rt-24*scale) { adjust=1; max_rt=31*scale; };
	        if (adjust) {
		  adjust=!adjust;
		  if (max_rt<32) max_rt=32;
		  scale=max_rt/32;
		  print_scale();
	        };
	      };
	      i=scale_rows(i);
	      j=scale_rows(j);
	      /* print bar (incoming) */
	      for (row=34;row>=3;row--) {
		if (i>0) attron(COLOR_PAIR(1));
		for (col=0;col<width;col++) mvwaddch(stdscr,row,col+5,ACS_HLINE);
		if (i>0) { attroff(COLOR_PAIR(1)); i--; }
	      };
	      /* print bar (outgoing) */
	      for (row=34;row>=3;row--) {
		if (j>0) attron(COLOR_PAIR(2));
		for (col=0;col<width;col++) mvwaddch(stdscr,row,2*width+5+col,ACS_HLINE);
		if (j>0) { attroff(COLOR_PAIR(2)); j--; }
	      };
	    } else if (show_only_if+6==y) if (strcmp("total",if_name)==0) show_only_if=0;
	  };
            break;
#endif
		case PLAIN_OUT_ONCE:
        case PLAIN_OUT:
			if (output_method==PLAIN_OUT && ansi_output) printf("\033[%d;2H",y);
            printf("%15s:",if_name); /* output the name */
            printf("%s ", values2str(0,stats,full_stats,multiplier,buffer,49));
			printf("%s ",values2str(1,stats,full_stats,multiplier,buffer,49));
			printf("%s\n",values2str(2,stats,full_stats,multiplier,buffer,49));
            break;
#ifdef HTML			
		case HTML_OUT:
            tmp_out_file=out_file==NULL ? stdout : out_file;
			fprintf(tmp_out_file,"<tr><td class=\"bwm-ng-name\">");
            print_html_string(tmp_out_file,if_name);
            fprintf(tmp_out_file,":</td><td class=\"bwm-ng-in\"><span class=\"bwm-ng-%s\">",
                    (stats.errors.in && output_unit!=ERRORS_OUT) ? "error" : "dummy");
            fprintf(tmp_out_file,"%s</span> </td><td class=\"bwm-ng-out\"><span class=\"bwm-ng-%s\">",
                    values2str(0,stats,full_stats,multiplier,buffer,49),
                    (stats.errors.out && output_unit!=ERRORS_OUT) ? "error" : "dummy");
            fprintf(tmp_out_file,"%s</span> </td><td class=\"bwm-ng-total\"><span class=\"bwm-ng-%s\">",
                    values2str(1,stats,full_stats,multiplier,buffer,49),
                    ((stats.errors.out || stats.errors.in) && output_unit!=ERRORS_OUT) ? "error" : "dummy" );
            fprintf(tmp_out_file,"%s</span></td></tr>\n",values2str(2,stats,full_stats,multiplier,buffer,49));
			fflush(tmp_out_file);
            break;
#endif
#ifdef CSV
        case CSV_OUT:
				tmp_out_file=out_file==NULL ? stdout : out_file;
                gettimeofday(&now, NULL);
                fprintf(tmp_out_file,"%1.6f%c%s%c",(((double)now.tv_sec * 1000000.0) + (double)now.tv_usec) / 1000000.0,csv_char,if_name,csv_char);
                if (output_type == RATE_OUT) {
                    stats_csv = &stats;
#if !NETSTAT_BSD_BYTES && !NETSTAT_NETBSD && NETSTAT
                    if (input_method!=NETSTAT_IN)
#endif
                    /* output Bytes/s */
                    fprintf(tmp_out_file,"%.2f%c%.2f%c%.2f%c%llu%c%llu%c",(double)(stats_csv->bytes.out*multiplier),csv_char,(double)(stats_csv->bytes.in*multiplier),
                        csv_char,(double)((stats_csv->bytes.out+stats_csv->bytes.in)*multiplier),csv_char,stats_csv->bytes.in,csv_char,stats_csv->bytes.out,csv_char);
                    /* show packets/s */
                    fprintf(tmp_out_file,"%.2f%c%.2f%c%.2f%c%llu%c%llu%c",(double)stats_csv->packets.out*multiplier,csv_char,(double)stats_csv->packets.in*multiplier,
                        csv_char,(double)(stats_csv->packets.out+stats_csv->packets.in)*multiplier,csv_char,stats_csv->packets.in,csv_char,stats_csv->packets.out,csv_char);
                    /* errors/s */
                    fprintf(tmp_out_file,"%.2f%c%.2f%c%llu%c%llu%c",stats_csv->errors.out*multiplier,csv_char,stats_csv->errors.in*multiplier,csv_char,stats_csv->errors.in,
                        csv_char,stats_csv->errors.out,csv_char);
                    /* show bits/s */
#if !NETSTAT_BSD_BYTES && !NETSTAT_NETBSD && NETSTAT
                    if (input_method!=NETSTAT_IN)
#endif
                    fprintf(tmp_out_file,"%.2f%c%.2f%c%.2f%c%llu%c%llu",(double)(stats_csv->bytes.out*multiplier*8),csv_char,(double)(stats_csv->bytes.in*multiplier*8),
                        csv_char,(double)((stats_csv->bytes.out+stats_csv->bytes.in)*multiplier*8),csv_char,stats_csv->bytes.in*8,csv_char,stats_csv->bytes.out*8);
                }
#if EXTENDED_STATS
                else if (output_type == SUM_OUT) {
                    stats_csv = &full_stats.sum;
#if !NETSTAT_BSD_BYTES && !NETSTAT_NETBSD && NETSTAT
                    if (input_method!=NETSTAT_IN)
#endif                    
                     /* output Bytes */
                     fprintf(tmp_out_file,"%llu%c%llu%c%llu%c",stats_csv->bytes.out,csv_char,stats_csv->bytes.in,csv_char,(stats_csv->bytes.out+stats_csv->bytes.in),csv_char);
                    /* show packets and errors */
                    fprintf(tmp_out_file,"%llu%c%llu%c%llu",stats_csv->packets.out,csv_char,stats_csv->packets.in,csv_char,(stats_csv->packets.out+stats_csv->packets.in));
                    fprintf(tmp_out_file,"%c%llu%c%llu",csv_char,stats_csv->errors.out,csv_char,stats_csv->errors.in);
                } else { /* MAX_OUT or AVG_OUT */
                    t_double_types stats_csv_d;
                    if (output_type == MAX_OUT)
                        stats_csv_d = full_stats.max;
                    else {
                        stats_csv_d.bytes.out = full_stats.avg.item_sum.bytes.out/full_stats.avg.items;
                        stats_csv_d.bytes.in = full_stats.avg.item_sum.bytes.in/full_stats.avg.items;
                        stats_csv_d.bytes.total = full_stats.avg.item_sum.bytes.total/full_stats.avg.items;
                        stats_csv_d.packets.out = full_stats.avg.item_sum.packets.out/full_stats.avg.items;
                        stats_csv_d.packets.in = full_stats.avg.item_sum.packets.in/full_stats.avg.items;
                        stats_csv_d.packets.total = full_stats.avg.item_sum.packets.total/full_stats.avg.items;
                        stats_csv_d.errors.out = full_stats.avg.item_sum.errors.out/full_stats.avg.items;
                        stats_csv_d.errors.in = full_stats.avg.item_sum.errors.in/full_stats.avg.items;
                        stats_csv_d.errors.total = full_stats.avg.item_sum.errors.total/full_stats.avg.items;
                    }
#if !NETSTAT_BSD_BYTES && !NETSTAT_NETBSD && NETSTAT
                    if (input_method!=NETSTAT_IN)
#endif
                    /* output Bytes/s */
                    fprintf(tmp_out_file,"%.2f%c%.2f%c%.2f%c",(double)stats_csv_d.bytes.out,csv_char,(double)stats_csv_d.bytes.in,csv_char,(double)stats_csv_d.bytes.total,csv_char);
                    /* show packets/s and errors/s */
                    fprintf(tmp_out_file,"%.2f%c%.2f%c%.2f",(double)stats_csv_d.packets.out,csv_char,(double)stats_csv_d.packets.in,csv_char,(double)stats_csv_d.packets.total);
                    fprintf(tmp_out_file,"%c%.2f%c%.2f",csv_char,(double)stats_csv_d.errors.out,csv_char,(double)stats_csv_d.errors.in);
                }
#endif
                fputc('\n',tmp_out_file);
			fflush(tmp_out_file);
            break;
#endif			
#ifdef JSON
        case JSON_OUT:
            print_json(if_name,stats,multiplier,full_stats);
            break;
#endif
    }
}

