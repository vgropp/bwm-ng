/******************************************************************************
 *  bwm-ng curses stuff                                                       *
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
#include "curses_tools.h"

#ifdef HAVE_CURSES
#ifndef WIN32
#include <sys/select.h>
#endif

/* wait up to msec for a key, returns ERR if there was none */
int get_key(int msec) {
    int key;
    timeout(msec);
    key=getch();
#ifndef WIN32
    if (key==ERR && !quit_pending && !resize_pending) {
        fd_set fds;
        struct timeval tv={0,0};
        FD_ZERO(&fds);
        FD_SET(STDIN_FILENO,&fds);
        /* readable without a key is the end of stdin and an error is a closed one, getch
         * doesnt wait anymore then */
        if (select(STDIN_FILENO+1,&fds,NULL,NULL,&tv)!=0) {
            tv.tv_sec=msec/1000;
            tv.tv_usec=(msec%1000)*1000;
            select(0,NULL,NULL,NULL,&tv);
        }
    }
#endif
    return key;
}

/* handle key input by user in gui (curses) mode */
void handle_gui_input(char c) {
    switch (c) {
        /* lets check for known keys */
        case '+': /* increase delay */
            delay+=100;
            break;
        case '-': /* decrease delay */
            if (delay>100) delay+=-100;
            break;
        case 'a':
        case 'A':
            show_all_if++;
            if (show_all_if>2) {
					show_all_if=0;
					clean_down_ifaces(); 
				}
            if (iface_list==NULL && show_all_if==1) show_all_if=2;
            /* get stats so all values are uptodate */
            get_iface_stats(0);
            break;
        case 's':
        case 'S':
            sumhidden=!sumhidden;
            /* get stats so all values are uptodate */
            get_iface_stats(0);
            break;
        case 'o':
        case 'O':
            /* cycle through the sort modes, without a list there is no order to use */
            do {
                if (++sort_mode>SORT_MAX) sort_mode=SORT_NONE;
            } while (sort_mode==SORT_LIST && (iface_list==NULL || iface_list[0]=='%'));
            break;
        case 'n':
        case 'N':
			do {
				input_method=input_method<<1;
				if (input_method>INPUT_MASK) input_method=1;
			} while (!(input_method & INPUT_MASK)
#ifdef RTACCT
					/* not all kernels have route realms */
					|| (input_method==RTACCT_IN && access(RTACCT_FILE,R_OK)!=0)
#endif
					);
            /* switched input, reset iface stats */
            free_iface_stats();
            break;
        case 'q':
        case 'Q':
            /* we are asked to exit */
            deinit(0, NULL);
            break;
        case 'd':
        case 'D':
        case 'k':
        case 'K':
	    if (output_method==CURSES2_OUT)
	      /* cycle through interfaces */
	      show_only_if++;
	    else
	      /* switch kilobyte/autoassign */
	      dynamic=!dynamic;
            break;
        case 'u':
        case 'U':
			if (output_method==CURSES_OUT) {
            if (output_unit<(!net_input_method(input_method) ? (input_method==LIBSTATDISK_IN ? 2 : 3) : 4)) 
               output_unit++;
            else 
					output_unit=1; 
			};
	      break;
#if EXTENDED_STATS            
        case 't':
        case 'T':
            if (output_type<TYPE_OUT_MAX)
                output_type++;
            else 
                output_type=1;
	    if (output_method==CURSES2_OUT) max_rt=32;
            break;
#endif            
        case 'h':
            print_online_help();
            break;
    }
}	

int init_curses(void) {
    struct winsize size;
	short fg,bg;
	mywin=initscr();
    if (mywin!=NULL && !(output_method==CURSES2_OUT && !has_colors() && !can_change_color())) {
        cbreak();
        noecho();
        nonl();
#if HAVE_CURS_SET        
        curs_set(0);
#endif        
		if (output_method==CURSES2_OUT) {
			start_color();
			pair_content(0,&fg,&bg);
			init_pair(1,fg,COLOR_GREEN); 
			init_pair(2,fg,COLOR_RED); 
			if (ioctl(fileno(stdout), TIOCGWINSZ, &size) == 0) { 
				cols=size.ws_col; 
				rows=size.ws_row; 
			}
		}
        return 1;
    } else {
        printf("curses newterm() failed: %s\n",strerror(errno));
        sleep(1);
        output_method=PLAIN_OUT;
        return 0;
    }
}

void sigwinch(int sig) {
     resize_pending=1;
}

void resize_curses(void) {
     struct winsize size;
     if (ioctl(fileno(stdout), TIOCGWINSZ, &size) == 0) { 
       if (endwin()==ERR) deinit(1, "failed to deinit curses: %s\n",strerror(errno));
       init_curses();
     }
}


#endif
