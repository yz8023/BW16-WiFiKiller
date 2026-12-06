# -*- coding: utf-8 -*-
from .home import HomePage
from .logs import LogsPage
from .drivers import DriversPage
from .serialmon import SerialPage
from .remote import RemotePage
from .guide import GuidePage
from .about import AboutPage

PAGES = [HomePage, GuidePage, SerialPage, RemotePage, LogsPage, DriversPage, AboutPage]
