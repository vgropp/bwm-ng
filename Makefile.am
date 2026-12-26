## Process this file with automake to produce Makefile.in

SUBDIRS = src

# man page
man_MANS = bwm-ng.1

# make check
TESTS = tests/run.sh tests/netstat.sh tests/rtacct.sh
AM_TESTS_ENVIRONMENT = BWM=src/bwm-ng; export BWM;

# we want these in the dist tarball
EXTRA_DIST = bwm-ng.1 bwm-ng.conf-example bwm-ng.css autogen.sh tests/run.sh tests/netstat.sh tests/rtacct.sh

