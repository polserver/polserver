#!/usr/bin/env python3

'''
Python Ultima Online text client (experiment)
Copyright (C) 2015-2016 Gabriele Tozzi

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software Foundation,
Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
'''

import asyncio
import sys
import collections
import struct
import logging
import socket
import ipaddress
import time
import traceback

from . import net
from . import packets
from . import brain


class status:
  ''' Decorator, checks that status is valid '''

  def __init__(self, status):
    self.status = status

  def __call__(self, f):
    def wrapper(*args, **kwargs):
      if args[0].status != self.status:
        raise StatusError("Status {} not valid, need {}".format(args[0].status, self.status))
      return f(*args, **kwargs)
    return wrapper


def logincomplete(f):
  ''' Decorator, check that login procedure is complete '''
  def wrapper(client, *args, **kwargs):
    if not client.lc or client.status != 'game':
      raise StatusError("Must complete login procedure before calling this")
    return f(client, *args, **kwargs)
  return wrapper


class UOBject:
  ''' Base class for an UO Object '''

  def __init__(self, client):
    ## Logging instance
    self.log = logging.getLogger(self.__class__.__name__)
    ## Client reference
    self.client = client

    ## Unique serial number
    self.serial = None
    ## Graphic ID
    self.graphic = None
    ## Color ID
    self.color = None
    ## X coordinate
    self.x = None
    ## Y coordinate
    self.y = None
    ## z coordinate
    self.z = None
    ## Facing
    self.facing = None


class Item(UOBject):
  ''' Represents an item in the world '''

  def __init__(self, client, pkt=None):
    super().__init__(client)

    ## Number of items in the stack
    self.amount = 1
    ## Status flags
    self.status = None
    ## optional parent (mobile/container)
    self.parent = None
    ## flag if its a multi
    self.ismulti = False
    ## flag if the server announced this item as an attackable one
    self.attackable = False
    ## current/max hit points, only sent for attackable items
    self.hp = None
    self.maxhp = None

    if pkt is not None:
      self.update(pkt)

  def update(self, pkt):
    ''' Update from packet '''
    if isinstance(pkt, dict):
      self.x = pkt['x']
      self.y = pkt['y']
      self.z = pkt['z']
      return
    if not isinstance(pkt, packets.ObjectInfoPacket) and not isinstance(pkt, packets.NewObjectInfoPacket):
      raise ValueError("Expecting a (New)DrawObjectPacket")
    self.serial = pkt.serial
    self.graphic = pkt.graphic
    self.amount = pkt.count
    self.x = pkt.x
    self.y = pkt.y
    self.z = pkt.z
    self.facing = pkt.facing
    self.color = pkt.color if pkt.color else 0
    self.status = pkt.flag
    if (self.graphic & 0x4000):
      self.ismulti = True
    elif isinstance(pkt, packets.NewObjectInfoPacket):
      self.ismulti = pkt.type == 0x2
    if isinstance(pkt, packets.NewObjectInfoPacket):
      self.attackable = pkt.type == 0x3

  def upgradeToContainer(self):
    ''' Upgrade this item to a container '''
    self.__class__ = Container
    self.upgrade()

  def use(self):
    ''' Uses the given item '''
    self.client.doubleClick(self)

  def __repr__(self):
    serial = hex(self.serial)
    graphic = hex(self.graphic)
    color = hex(self.color)
    return "{} {} {} graphic {} color {} at {},{},{} facing {}".format(
        self.amount, "Multi" if self.ismulti else "Item", serial, graphic, color, self.x, self.y, self.z, self.facing )


class Container(Item):
  ''' A special representation of item '''

  def __init__(self, client):
    super().__init__(client)
    self.upgrade()

  def upgrade(self):
    ''' Called when an Item's class has just been changed to container '''

    ## The Content, none if still not received
    self.content = None

  def addItem(self, pkt):
    ''' Adds an item to container, from packet or dictionary '''
    if type(pkt) == dict:
      it = pkt
    elif isinstance(pkt, packets.AddItemToContainerPacket):
      it = pkt.__dict__
    else:
      raise ValueError("Expecting a AddItem(s)ToContainerPacket")

    if it['serial'] in self.client.objects.keys():
      item = self.client.objects[it['serial']]
    else:
      item = Item(self.client)
      item.serial = it['serial']
      self.client.objects[it['serial']] = item
    # An item moved between two containers is only announced in its new one,
    # so drop it from the old one here to keep the contents believable
    if isinstance(item.parent, Container) and item.parent.content:
      item.parent.content = [i for i in item.parent.content if i is not item]

    item.graphic = it['graphic']
    item.amount = it['amount']
    item.x = it['x']
    item.y = it['y']
    item.color = it['color']
    # The container slot the server filed it under: 0x25 calls it slotindex, 0x3C slot
    item.slot = it.get('slotindex', it.get('slot'))
    item.parent = self

    if self.content is None:
      self.content = []
    self.content.append(item)

  def __iter__(self):
    return self.content.__iter__()

  def __next__(self):
    return self.content.__next__()

  def __getitem__(self, key):
    return self.content[key]

class Corpse(Container):
  equip = None

  def __init__(self, client):
    super().__init__(client)


class Mobile(UOBject):
  ''' Represents a mobile in the world '''

  # Constants for equipment layers
  LAYER_NONE        = 0x00 #  0. Not used?
  LAYER_HAND1       = 0x01 #  1. One handed weapon.
  LAYER_HAND2       = 0x02 #  2. Two handed weapon, shield or misc.
  LAYER_SHOES       = 0x03 #  3. Shoes.
  LAYER_PANTS       = 0x04 #  4. Pants.
  LAYER_SHIRT       = 0x05 #  5. Shirt.
  LAYER_HELM        = 0x06 #  6. Helm or Hat.
  LAYER_GLOVES      = 0x07 #  7. Gloves.
  LAYER_RING        = 0x08 #  8. Ring.
  LAYER_TALISMAN    = 0x09 #  9. Talisman. (since POL097, Mondain's Legacy)
  LAYER_NECK        = 0x0a # 10. Neck.
  LAYER_HAIR        = 0x0b # 11. Hair
  LAYER_WAIST       = 0x0c # 12. Waist (half apron).
  LAYER_CHEST       = 0x0d # 13. Torso (inner) (chest armor).
  LAYER_WRIST       = 0x0e # 14. Bracelet.
  LAYER_PACK2       = 0x0f # 15. Unused (backpack, but ord. bp is 0x15).
  LAYER_BEARD       = 0x10 # 16. Facial hair.
  LAYER_TUNIC       = 0x11 # 17. Torso (middle) (tunic, sash etc.).
  LAYER_EARS        = 0x12 # 18. Earrings.
  LAYER_ARMS        = 0x13 # 19. Arms.
  LAYER_CAPE        = 0x14 # 20. Back (cloak). (Also Quivers in Mondain's Legacy)
  LAYER_PACK        = 0x15 # 21. Backpack
  LAYER_ROBE        = 0x16 # 22. Torso (outer) (robe)
  LAYER_SKIRT       = 0x17 # 23. Legs (outer) (skirt/robe).
  LAYER_LEGS        = 0x18 # 24. Legs (inner) (leg armor).
  LAYER_MOUNT       = 0x19 # 25. Mount (horse, ostard etc.).
  LAYER_VENDORSTOCK = 0x1a # 26. This vendor will sell and restock.
  LAYER_VENDOREXTRA = 0x1b # 27. This vendor will resell to players but not restock.
  LAYER_VENDORBUY   = 0x1c # 28. This vendor can buy from players but does not stock.
  LAYER_BANKBOX     = 0x1d # 29. Contents of bankbox
  LAYER_TRADE       = 0x1e # 30. Can be multiple of these, do not use directly.

  # Constants for notoriety
  NOTO_INNOCENT = 1
  NOTO_FRIEND   = 2
  NOTO_ANIMAL   = 3
  NOTO_CRIMINAL = 4
  NOTO_ENEMY    = 5
  NOTO_MURDERER = 6
  NOTO_INVUL    = 7

  def __init__(self, client, pkt=None):
    super().__init__(client)

    ## Status flags
    ## 0x00: Normal
    ## 0x01: Unknown
    ## 0x02: Can Alter Paperdoll
    ## 0x04: Poisoned
    ## 0x08: Golden Health
    ## 0x10: Unknown
    ## 0x20: Unknown
    ## 0x40: War Mode
    self.status = None
    ## War mode flag
    self.war = None
    ## Notoriety
    ## 0x1: Innocent (Blue)
    ## 0x2: Friend (Green)
    ## 0x3: Grey (Grey - Animal)
    ## 0x4: Criminal (Grey)
    ## 0x5: Enemy (Orange)
    ## 0x6: Murderer (Red)
    ## 0x7: Invulnerable (Yellow)
    self.notoriety = None
    ## Hit Points
    self.hp = None
    ## Max Hit Points
    self.maxhp = None
    ## Mana
    self.mana = None
    ## Max Mana
    self.maxmana = None
    ## Stamina
    self.stam = None
    ## Max Stamina
    self.maxstam = None
    ## Equip serials list, by layer (None = unknown)
    self.equip = None
    ## Secure trade container, while this mobile is trading (None = not trading)
    self.tradecont = None

    if pkt is not None:
      self.update(pkt)

  def update(self, pkt):
    ''' Update from packet '''
    if isinstance(pkt, dict):
      self.x = pkt['x']
      self.y = pkt['y']
      self.z = pkt['z']
      return
    if isinstance(pkt, packets.WornItemPacket):
      if pkt.serial in self.client.objects.keys():
        item = self.client.objects[pkt.serial]
      else:
        item = Item(self.client)
        item.serial = pkt.serial
        self.client.objects[item.serial] = item
        item.graphic = pkt.graphic
        item.color = pkt.color
        item.parent = self

      self.equip[pkt.layer] = item
      return

    if not isinstance(pkt, packets.UpdatePlayerPacket) and not isinstance(pkt, packets.DrawObjectPacket) and not isinstance(pkt, packets.NewObjectInfoPacket):
      raise ValueError("Expecting an UpdatePlayerPacket or DrawObjectPacket")
    self.serial = pkt.serial
    self.graphic = pkt.graphic
    self.x = pkt.x
    self.y = pkt.y
    self.z = pkt.z
    self.facing = pkt.facing
    self.color = pkt.color
    self.status = pkt.flag
    if hasattr(pkt, 'notoriety'):
      self.notoriety = pkt.notoriety

    # Handle equip
    if isinstance(pkt, packets.DrawObjectPacket):
      self.equip = {}
      for eq in pkt.equip:
        serial = eq['serial']
        if serial in self.client.objects.keys():
          item = self.client.objects[serial]
        else:
          item = Item(self.client)
          item.serial = eq['serial']
          self.client.objects[item.serial] = item
        item.graphic = eq['graphic']
        item.color = eq['color']
        item.parent = self

        self.equip[eq['layer']] = item

  async def getEquipByLayer(self, layer):
    ''' Returns item equipped in the given layer '''
    # Bounded: an unbounded wait parks the brain, which the shard cannot tell from a
    # dead client.
    if not await self.client.waitFor(lambda: self.equip is not None, 5):
      raise RuntimeError(
          "mobile 0x{:02X} was never sent its equipment".format(self.serial))
    return self.equip[layer]

  def __repr__(self):
    return "Mobile 0x{serial:02X} graphic 0x{graphic:02X} color 0x{color:02X} at {x},{y},{z} facing {facing}".format(**self.__dict__)


class Player(Mobile):
  ''' Represents the current player '''

  def __init__(self, client):
    super().__init__(client)

    ## Current target serial
    self.target = None

  async def openBackPack(self):
    ''' Opens player's backpack, waits for it to be loaded '''
    bp = await self.getEquipByLayer(self.LAYER_PACK)
    if not isinstance(bp, Container):
      self.client.doubleClick(bp)
      if not await self.client.waitFor(lambda: isinstance(bp, Container) and hasattr(bp,"content"),5):
        return None
    if not await self.client.waitFor(lambda: bp.content is not None, 5):
      return None
    return bp

  def inRange(self, obj):
    if obj.x is None or obj.y is None:
      return True
    delta = max(abs(obj.x - self.x), abs(obj.y - self.y))
    if not isinstance(obj,Item):
      return self.client.view_range >= delta
    elif not obj.ismulti and not obj.parent:
      return self.client.view_range >= delta
    return True # we dont know the dimensions or container item


class Target:
  ''' Represents an active target '''

  # Constants for what
  OBJECT = packets.TargetCursorPacket.OBJECT
  LOCATION = packets.TargetCursorPacket.LOCATION

  # Constants for type
  NEUTRAL = packets.TargetCursorPacket.NEUTRAL
  HARMFUL = packets.TargetCursorPacket.HARMFUL
  HELPFUL = packets.TargetCursorPacket.HELPFUL

  def __init__(self, client, pkt):
    assert isinstance(pkt, packets.TargetCursorPacket)

    self.client = client

    self.what = pkt.what
    self.id = pkt.id
    self.type = pkt.type

  def target(self, obj):
    ''' Sends a target for the given object '''
    po = packets.TargetCursorPacket()
    assert self.what == po.OBJECT
    po.fill(self.what, self.id, self.type, obj.serial)
    self.client.target = None
    self.client.queue(po)

  def targetLocation(self, x, y, z, graphic):
    po = packets.TargetCursorPacket()
    assert self.what == po.LOCATION
    po.fill(self.what, self.id, self.type, 0, x, y, z, graphic)
    self.client.target = None
    self.client.queue(po)

  def cancel(self):
    ''' Dismisses the cursor without picking anything, the way Escape does
    '''
    po = packets.TargetCursorPacket()
    po.fill(po.OBJECT, self.id, po.NEUTRAL, 0, 0xffff, 0xffff, 0, 0)
    self.client.target = None
    self.client.queue(po)


class Speech:
  ''' Represents something that has been spoken '''

  # Constants for type
  SAY       = 0x00
  BROADCAST = 0x01
  EMOTE     = 0x02
  SYSTEM    = 0x06
  MESSAGE   = 0x07
  WHISPER   = 0x08
  YELL      = 0x09
  SPELL     = 0x0a
  GUILD     = 0x0d
  ALLIANCE  = 0x0e
  COMMAND   = 0x0f

  def __init__(self, client, pkt):
    # a cliloc message is the same thing with a number the client looks up in
    # its own table in place of the text, and arguments instead of a language.
    # The affix variant glues a plain string to that text, before it or after
    self.cliloc = None
    self.lang = None
    self.affix = None
    if isinstance(pkt, packets.SendSpeechPacket):
      self.unicode = False
    elif isinstance(pkt, packets.UnicodeSpeechPacket):
      self.unicode = True
      self.lang = pkt.lang
    elif isinstance(pkt, packets.ClilocMsgPacket):
      self.unicode = True
      self.cliloc = pkt.cliloc
    elif isinstance(pkt, packets.ClilocAffixMsgPacket):
      self.unicode = True
      self.cliloc = pkt.cliloc
      self.affix = pkt.affix
      self.prepend = pkt.flag & packets.ClilocAffixMsgPacket.FLAG_PREPEND
    else:
      assert False

    self.client = client

    self.serial = pkt.serial
    self.model = pkt.model
    self.type = pkt.type
    self.color = pkt.color
    self.font = pkt.font
    self.name = pkt.name
    self.msg = pkt.args if self.cliloc is not None else pkt.msg

  def typeName(self):
    ''' Returns type as string '''
    if self.type == self.SAY:
      return "Say"
    elif self.type == self.BROADCAST:
      return "Broadcast"
    elif self.type == self.EMOTE:
      return "Emote"
    elif self.type == self.SYSTEM:
      return "System"
    elif self.type == self.MESSAGE:
      return "Message"
    elif self.type == self.WHISPER:
      return "Whisper"
    elif self.type == self.YELL:
      return "Yell"
    elif self.type == self.SPELL:
      return "Spell"
    elif self.type == self.GUILD:
      return "Guild Chat"
    elif self.type == self.ALLIANCE:
      return "Alliance Chat"
    elif self.type == self.COMMAND:
      return "Command prompt"
    return "Unknown message"

  def __str__(self):
    if self.type == self.SAY:
      return "{}: {}".format(self.name, self.msg)
    elif self.type == self.EMOTE:
      return "{} {}".format(self.name, self.msg)
    elif self.type == self.WHISPER:
      return "{} whispers: {}".format(self.name, self.msg)
    elif self.type == self.YELL:
      return "{} yells: {}".format(self.name, self.msg)
    return "[{}] {}: {}".format(self.typeName().upper(), self.name, self.msg)

  def __repr__(self):
    p = "u" if self.unicode else ""
    if self.cliloc is not None:
      return '{} from 0x{:02X} ({}): cliloc {} {}"{}"'.format(
          self.typeName(), self.serial, self.name, self.cliloc, p, self.msg)
    return '{} from 0x{:02X} ({}): {}"{}"'.format(
        self.typeName(), self.serial, self.name, p, self.msg)


class Direction:
  ''' Represents a direction (movement, facing) '''

  # Constants for id (cardinal points)
  N  = 0
  NE = 1
  E  = 2
  SE = 3
  S  = 4
  SW = 5
  W  = 6
  NW = 7

  def __init__(self, id):
    if id < 0 or id > 7:
      raise ValueError('valid direction ids are 0-7')
    self.id = id


class _Failed:
  ''' Carries the reader task's exception to the loop, in the queue's own order '''

  def __init__(self, exception):
    self.exception = exception


async def supervise(log, ctask, btask, grace=5.0):
  '''! Runs a client task and its brain task, ending both when either ends.

  Whichever finishes first, the other is given a bounded chance to wind down by
  itself - a client that has just crashed has handed the brain an EVT_CLIENT_CRASH
  and the brain should get to act on it - and is then cancelled.

  Both results are then read, so a failure in either reaches the caller rather than
  being left for the loop to mention once nobody is looking.
  '''
  await asyncio.wait({ctask, btask}, return_when=asyncio.FIRST_COMPLETED)
  pending = [t for t in (ctask, btask) if not t.done()]
  for t in pending:
    try:
      await asyncio.wait_for(asyncio.shield(t), grace)
    except asyncio.TimeoutError:
      log.warning("%s did not wind down in %.0fs, cancelling it", t.get_name(), grace)
      t.cancel()
    except Exception:
      pass
  if pending:
    await asyncio.gather(*pending, return_exceptions=True)
  # The client first: when both failed, the client's failure is the cause.
  for t in (ctask, btask):
    if not t.cancelled():
      t.result()


class Client:
  ''' The main client instance.

  Owns three tasks: the loop below, a reader filling its queue, and the keep-alive.
  Whoever starts it holds the loop's task and is told when it ends.
  '''

  ## Minimum interval between two pings
  PING_INTERVAL = 30
  ## Login handshake timeout. Nothing may wait unbounded: a stuck login holds up the client
  ## tests.
  LOGIN_TIMEOUT = 30
  ## Version sent to server
  VERSION = '7.0.9.1'
  ## Language sent to server
  LANG = 'ENU'
  ## The real client keeps five of the six keys the server seeds.
  FASTWALK_SLOTS = 5

  def __init__(self, id=None):
    idstr=''if id is None else str(id)
    ## Names this client's tasks, so a traceback says which one it came out of
    self.name = 'Client' + idstr
    self.id = id

    ## Packets and todos in arrival order, in one queue so the loop waits on one thing.
    self._inbox = asyncio.Queue()
    ## The client's own task and the two it owns, once start() has run
    self._task = None
    self._reader = None
    self._pinger = None
    ## What killed this client, for whoever asks after the fact
    self._crash = None
    ## Dict info about last server connected to {ip, port, user, pass}
    self.server = None
    ## Current client status, one of:
    ## - disconnected: The client is not connected
    ## - connected: Connected and logged in, server not selected
    ## - loggedin: Connected to game server, character not selected
    self.status = 'disconnected'
    ## Login complete, will be false during the initial fase of the game
    self.lc = False
    ## Set by the expect_disconnect todo: the server is about to drop this client, and the drop
    ## ends it rather than counting as a crash.
    self.disconnect_expected = False
    ## Set once this client has stopped for any reason. Waiters watch it instead of
    ## polling.
    self.stopped = asyncio.Event()
    ## When to send next ping
    self.ping = 0
    ## Barrier pings awaiting an echo, oldest first, as (cookie, token). Cookie 0 is
    ## the keep-alive's and is never used here.
    self._syncPending = collections.deque()
    self._syncCookie = 0
    # Pulsed once the loop has handled a read. waitFor() blocks on it.
    self._stateChanged = asyncio.Event()
    ## Logger, for internal usage
    self.log = logging.getLogger('client'+idstr)
    ## Features sent with 0xb9 packet
    self.features = None
    ## Flags sent with 0xa9 packet
    self.flags = None
    ## Locations sent with 0xa9 packets
    self.locs = None
    ## Last move sequence number used
    self.moveid = -1
    ## Unacknowledged moves
    self.unmoves = collections.deque()
    ## Fastwalk keys, 0 for an empty slot. The core never fills them, so moves send 0.
    self.fastwalk = [0] * self.FASTWALK_SLOTS

    ## Reference to player, character instance
    self.player = None
    ## Dictionary of Objects (Mobiles and Items) around, by serial
    self.objects = {}
    ## Reference to current active target, if any
    self.target = None

    ## Current Realm's width
    self.width = None
    ## Current Realm's height
    self.height = None

    ## Current cursor (0 = Felucca, unhued / BRITANNIA map. 1 = Trammel, hued gold / BRITANNIA map, 2 = (switch to) ILSHENAR map)
    self.cursor = None

    self.disable_item_logging = False # do not signal or log new items
    self.view_range = 18 # default client view range
    self.auto_delete_objs = True
    self.weather_events = False # weather/light events, for the tests that assert on them

    self.gumps=[] # open gumps
    self.next_gump_reply=None # armed by the gump_reply todo, consumed by the next gump
    self.next_menu_choice=None # armed by the menu_choice todo, consumed by the next menu
    self.multi_placement=None # the last multi placement cursor, answered by placeMulti()
    self.next_prompt_reply=None # armed by the prompt_reply todo, consumed by the next prompt
    # armed by the dialog_reply todo, keyed by dialog kind, consumed by the next one of that kind
    self.next_dialog_reply={}

    ## Serial of the mobile currently traded with, None when not trading
    self.trade = None

    ## Serial of the house whose design is being edited, None when not editing
    self.house = None

    ## The last map packet seen per map serial, by serial
    self.maps = {}

  @status('disconnected')
  async def connect(self, host, port, user, pwd, clientinfo=None):
    '''! Connnects to the server, returns a list of gameservers
      @param host string: Server IP address or hostname
      @param port string: Server port
      @param clientinfo dict: the fields of a 0xD9 hardware report to send after the
                              server list, or None to send none
      @param user string: Username
      @param pwd string: Password
      @return list of dicts{name, tz, full, idx, ip}
      @throws LoginDeniedError
    '''

    try:
      ip = ipaddress.ip_address(host)
    except ValueError:
      self.log.info('resolving %s', host)
      ip = ipaddress.ip_address(socket.gethostbyname(host))

    self.server = {
      'ip': ip,
      'port': port,
      'user': user,
      'pass': pwd,
    }

    self.log.info('connecting')
    self.net = await net.Network.connect(self.server['ip'], self.server['port'])

    # Send IP as key (will not use encryption)
    if int(self.VERSION[0])<=4:
      self.queue(ipaddress.ip_address(self.server['ip']).packed)
    else:
      po = packets.SeedPacket()
      po.fill(ipaddress.ip_address(self.server['ip']).packed, self.VERSION)
      self.queue(po)

    # Send account login request
    self.log.info('logging in')
    po = packets.LoginRequestPacket()
    po.fill(self.server['user'], self.server['pass'])
    self.queue(po)

    # Get servers list
    pkt = await self.receive((packets.ServerListPacket, packets.LoginDeniedPacket))
    if isinstance(pkt, packets.LoginDeniedPacket):
      self.log.error('login denied')
      raise LoginDeniedError(pkt.reason)

    # A real client sends its hardware report here, right after the server list.
    if clientinfo is not None:
      po = packets.HardwareInfoPacket()
      po.fill(**clientinfo)
      self.queue(po)

    self.log.debug("Received serverlist: %s", str(pkt.servers))

    self.status = 'connected'
    return pkt.servers

  @status('connected')
  async def selectServer(self, idx):
    ''' Selects the game server with the given idx '''
    self.log.info('selecting server %d', idx)
    self.queue(struct.pack('>BH', 0xa0, idx))

    pkt = await self.receive(packets.ConnectToGameServerPacket)
    ip = '.'.join(map(str, pkt.ip))
    self.log.info("Connecting to gameserver ip %s, port %s (key %s)", ip, pkt.port, pkt.key)

    # Connect
    self.net.close()
    await self.net.wait_closed()
    self.net = await net.Network.connect(ip, pkt.port)

    # Send key
    bkey = struct.pack('>I', pkt.key)
    self.queue(bkey)

    # Send login
    self.log.info('logging in')
    po = packets.GameServerLoginPacket()
    po.fill(pkt.key, self.server['user'], self.server['pass'])
    self.queue(po)

    # From now on, server will use compression
    self.net.compress = True

    # Get features packet
    pkt = await self.receive(packets.EnableFeaturesPacket)
    self.features = pkt.features

    # Get character selection
    pkt = await self.receive(packets.CharactersPacket)
    self.flags = pkt.flags
    self.locs = pkt.locs

    self.status = 'loggedin'
    return pkt.chars

  @status('loggedin')
  async def createCharacter(self, name, idx, packet=None, **kwargs):
    '''! Creates a character in the given slot and enters the game with it
    @param packet str: "f8" for the 7.0.16+ request with four skills, else the 0x00 one
    '''
    self.log.info('creating character #%d %s', idx, name)
    if packet == 'f8':
      po = packets.CreateCharacter70160Packet()
    else:
      po = packets.CreateCharacterPacket()
    po.fill(name, idx, **kwargs)
    self.queue(po)

    self.status = 'game'

  @status('loggedin')
  async def deleteCharacter(self, idx, password):
    '''! Deletes a character from the character list
    @return list of the character names the server sends back
    @throws LoginDeniedError when the server refuses
    '''
    self.log.info('deleting character #%d', idx)
    po = packets.DeleteCharacterPacket()
    po.fill(password, idx)
    self.queue(po)
    # the list comes again as at login, after the features packet
    while True:
      pkt = await self.receive((packets.CharactersPacket, packets.LoginDeniedPacket,
                                packets.EnableFeaturesPacket))
      if isinstance(pkt, packets.LoginDeniedPacket):
        raise LoginDeniedError(pkt.reason)
      if isinstance(pkt, packets.CharactersPacket):
        return [c['name'] for c in pkt.chars]

  @status('loggedin')
  async def selectCharacter(self, name, idx):
    ''' Login the character with the given name '''
    self.log.info('selecting character #%d %s', idx, name)
    po = packets.LoginCharacterPacket()
    po.fill(name, idx)
    self.queue(po)

    self.status = 'game'

  @status('game')
  def start(self, ai):
    """! Starts the client task.
    @return Task: the client's task, for the caller to watch
    """
    if not isinstance(ai, brain.Brain):
      raise RuntimeError("Unknown brain, expecting a Brain instance, got {}".format(type(ai)))
    self.brain = ai
    self._task = asyncio.create_task(self._run(), name=self.name)
    return self._task

  async def _run(self):
    ''' The client task itself '''
    try:
      self._reader = asyncio.create_task(self._readLoop(), name=self.name + '-net')
      self._pinger = asyncio.create_task(self._pingLoop(), name=self.name + '-ping')
      await self._loop()
    except asyncio.CancelledError:
      raise
    except Exception as e:
      self._crash = e
      if isinstance(e, net.Disconnected) and not self.lc:
        # The server closed the connection before login finished, as it does for a
        # refused character creation. End this client without failing the run.
        self.log.info('server closed the connection before the login completed')
        return
      if isinstance(e, LoginDeniedError) and not self.lc:
        # The caller decides whether the refusal was expected, so it is not logged as a crash.
        self.log.info('server refused the character request')
        raise
      if isinstance(e, net.Disconnected) and self.disconnect_expected:
        self.log.info('server closed the connection, as the test expected')
        self.brain.event(brain.Event(brain.Event.EVT_DISCONNECTED))
        return
      msg = ''.join(traceback.format_exception(type(e), e, e.__traceback__))
      self.log.critical(msg)
      self.brain.event(brain.Event(brain.Event.EVT_CLIENT_CRASH, exception=e))
      # Raised, not swallowed: a client that dies quietly leaves the shard waiting.
      raise
    finally:
      for t in (self._reader, self._pinger):
        if t is not None:
          t.cancel()
      # Release everyone waiting on this client before the socket goes.
      self.stopped.set()
      self.brain.started.set()
      self.brain.wakeup.set()
      self._pulse()
      # Leaving the loop is not enough to end the session: the socket would stay open and the
      # server would go on counting the character as online, which matters as soon as one client
      # goes while the rest of the run continues.
      self.log.info('closing connection')
      try:
        self.net.close()
        await self.net.wait_closed()
      except Exception:
        pass

  async def _readLoop(self):
    '''! Takes packets off the stream and hands them to the loop.

    Apart from the loop so the loop has one thing to wait on. Nothing here gives
    way while the buffer can still produce a packet, so everything one read brought
    in reaches the queue before the loop next runs and is handled as one burst.
    '''
    try:
      while True:
        self._inbox.put_nowait(await self.net.recv())
    except asyncio.CancelledError:
      raise
    except Exception as e:
      # Hand the loop the failure, so it stops waiting on a dead reader.
      self._inbox.put_nowait(_Failed(e))

  async def _pingLoop(self):
    ''' Keeps the connection alive while nothing else is going on '''
    while True:
      await asyncio.sleep(self.PING_INTERVAL)
      if self.lc:
        po = packets.PingPacket()
        po.fill(0)
        self.queue(po)

  def _pulse(self):
    '''! Says that client state has moved on, for everyone in waitFor().

    set() then clear(): set() resolves every waiter that is already waiting, and
    clear() only arms the flag for the next round - it cannot take back a wakeup
    that has already been handed out.
    '''
    self._stateChanged.set()
    self._stateChanged.clear()

  @status('game')
  async def _loop(self):
    ''' The game loop '''
    while True:
      item = await self._inbox.get()

      # Take everything queued at once: a burst handled one packet per turn would be
      # seen half applied.
      handled = todo = False
      while True:
        if isinstance(item, _Failed):
          raise item.exception
        if isinstance(item, brain.Event):
          if not self.processTodo(item):
            return
          todo = True
        else:
          self.handlePacket(item)
          handled = True
        if self._inbox.empty():
          break
        item = self._inbox.get_nowait()

      if handled:
        self._pulse()

      # Walks everything the client knows, so run it only when something may have left range.
      if (handled or todo) and self.player and self.auto_delete_objs:
        self.dropOutOfRange()

      await self.net.drain()

  def dropOutOfRange(self):
    ''' Forgets the objects that are no longer close enough to be seen '''
    for key in list(self.objects.keys()):
      obj = self.objects[key]
      if isinstance(obj,Item) and obj.parent:
        continue
      if self.player.serial == obj.serial:
        continue
      if not self.player.inRange(obj):
        if isinstance(obj,Container) and obj.content:
          for c in obj.content:
            del self.objects[c.serial]
        del self.objects[key]

  @status('game')
  def handlePacket(self, pkt):
    self.log.debug(pkt)
    ''' Handles an incoming packet '''
    if isinstance(pkt, packets.LoginDeniedPacket):
      self.log.error('login denied')
      raise LoginDeniedError(pkt.reason)

    elif isinstance(pkt, packets.PingPacket):
      self.handlePingPacket(pkt)

    elif isinstance(pkt, packets.CharLocaleBodyPacket):
      self.handleCharLocaleBodyPacket(pkt)

    elif isinstance(pkt, packets.DrawGamePlayerPacket):
      self.handleDrawGamePlayerPacket(pkt)

    elif isinstance(pkt, packets.DrawObjectPacket):
      self.handleDrawObjectPacket(pkt)

    elif isinstance(pkt, packets.ObjectInfoPacket):
      self.handleObjectInfoPacket(pkt)
    elif isinstance(pkt, packets.NewObjectInfoPacket):
      self.handleObjectInfoPacket(pkt)

    elif isinstance(pkt, packets.UpdatePlayerPacket):
      assert self.lc
      self.objects[pkt.serial].update(pkt)
      self.log.info("Updated mobile: %s", self.objects[pkt.serial])
      # same as a refreshed item: silent otherwise, and UpdateMobile() is the re-send
      self.brain.event(brain.Event(brain.Event.EVT_REFRESH_OBJ, serial=pkt.serial,
          graphic=pkt.graphic, color=self.objects[pkt.serial].color))

    elif isinstance(pkt, packets.DeleteObjectPacket):
      assert self.lc
      if pkt.serial in self.objects:
        obj = self.objects[pkt.serial]
        # Delete the object from equipment
        if isinstance(obj, Item) and obj.parent is not None and (isinstance(obj.parent, Mobile) or isinstance(obj.parent, Corpse)):
          parent = obj.parent
          if parent.equip is not None:
            parent.equip = {key:val for key, val in parent.equip.items() if val != obj}
        elif isinstance(obj, Item) and isinstance(obj.parent, Container) and obj.parent.content:
          obj.parent.content = [i for i in obj.parent.content if i is not obj]

        if not self.disable_item_logging:
          obj=self.objects[pkt.serial]
          self.log.info("Object 0x%X went out of sight", pkt.serial)
          self.brain.event(brain.Event(brain.Event.EVT_REMOVED_OBJ, serial=pkt.serial, oldpos=[obj.x,obj.y,obj.z]))
        del self.objects[pkt.serial]
      else:
        self.log.warn("Server requested to delete 0x%X but i don't know it", pkt.serial)

    elif isinstance(pkt, packets.AddItemToContainerPacket):
      assert self.lc
      self.addItemToContainer(pkt.__dict__)

    elif isinstance(pkt, packets.AddItemsToContainerPacket):
      assert self.lc
      for it in pkt.items:
        self.addItemToContainer(it)

    elif isinstance(pkt, packets.WarModePacket):
      self.player.war = pkt.war
      self.brain.event(brain.Event(brain.Event.EVT_WAR_MODE, war=pkt.war))

    elif isinstance(pkt, packets.FightOccuringPacket):
      self.log.info("0x%X swings at 0x%X", pkt.attacker, pkt.defender)
      self.brain.event(brain.Event(brain.Event.EVT_FIGHT_OCCURING,
        attacker=pkt.attacker, defender=pkt.defender))

    elif isinstance(pkt, packets.AllowAttackPacket):
      assert self.lc
      self.player.target = pkt.serial
      self.log.info("Target set to 0x%X", self.player.target)
      self.brain.event(brain.Event(brain.Event.EVT_ATTACK, serial=pkt.serial))

    elif isinstance(pkt, packets.UpdateHealthPacket):
      self.handleUpdateVitalPacket(pkt, 'hp', 'maxhp', brain.Event.EVT_HP_CHANGED)

    elif isinstance(pkt, packets.DeathActionPacket):
      self.log.info("Got death for %x, corpse %x", pkt.serial, pkt.corpse_serial)
      item = Corpse(self)
      item.serial = pkt.corpse_serial
      self.objects[item.serial] = item

    elif isinstance(pkt, packets.CorpseEquipmentPacket):
      # We don't add teh item, as there is a follow-up `AddItemsToContainerPacket`
      # that creates them.
      self.log.info("Got corpse equipment for %s, equip %s", pkt.serial, pkt.equip)
      if pkt.serial in self.objects:
        corpse = self.objects[pkt.serial]
        if isinstance(corpse, Corpse):
          corpse.equip = {}
          for item in pkt.equip:
            corpse.equip[item['layer']] = item['serial']


    elif isinstance(pkt, packets.UpdateManaPacket):
      self.handleUpdateVitalPacket(pkt, 'mana', 'maxmana', brain.Event.EVT_MANA_CHANGED)

    elif isinstance(pkt, packets.UpdateStaminaPacket):
      self.handleUpdateVitalPacket(pkt, 'stam', 'maxstam', brain.Event.EVT_STAM_CHANGED)

    elif isinstance(pkt, packets.GeneralInfoPacket):
      self.handleGeneralInfoPacket(pkt)

    elif isinstance(pkt, packets.DrawContainerPacket):
      if pkt.gump == packets.DrawContainerPacket.GUMP_VENDOR:
        # A vendor buy window carries the vendor's serial, and its two containers were already
        # sent as worn items on the vendor.
        pass
      else:
        cont = self.objects[pkt.serial]
        assert isinstance(cont, Item)
        if not isinstance(cont, Container):
          # Upgrade the item to a Container
          cont.upgradeToContainer()

    elif isinstance(pkt, packets.TipWindowPacket):
      assert self.lc
      self.log.info("Received tip: %s", pkt.msg.replace('\r','\n'))
      # "flag" is 0 for a tip and 1 for an update; the core writes 0 either way,
      # both for a 0xA7 answer and for SendStringAsTipWindow
      self.brain.event(brain.Event(brain.Event.EVT_TIP_WINDOW, flag=pkt.flag,
          tipid=pkt.tipid, text=pkt.msg))

    elif isinstance(pkt, packets.SendSpeechPacket) or isinstance(pkt, packets.UnicodeSpeechPacket):
      speech = Speech(self, pkt)
      if self.lc:
        self.log.info('%s', speech)
      else:
        self.log.warn('EARLY %s', speech)
      self.brain.event(brain.Event(brain.Event.EVT_SPEECH, speech=speech))

    elif isinstance(pkt, (packets.ClilocMsgPacket, packets.ClilocAffixMsgPacket)):
      speech = Speech(self, pkt)
      if self.lc:
        self.log.info('%s', speech)
      else:
        self.log.warn('EARLY %s', speech)
      self.brain.event(brain.Event(brain.Event.EVT_CLILOC, speech=speech))

    elif isinstance(pkt, packets.WorldmapQueryPacket):
      # where the server says the rest of the party or guild is
      self.brain.event(brain.Event(brain.Event.EVT_WORLDMAP,
        subcmd = pkt.subcmd, locations = pkt.locations, members = pkt.members))

    elif isinstance(pkt, packets.AllNamesPacket):
      # the answer to an all names request, one packet per mobile
      self.brain.event(brain.Event(brain.Event.EVT_ALL_NAMES,
        serial = pkt.serial, name = pkt.name))

    elif isinstance(pkt, packets.TargetCursorPacket):
      if pkt.type == packets.TargetCursorPacket.CANCEL:
        if self.target is not None:
          self.log.info('server cancelled target cursor 0x%X', self.target.id)
        self.target = None
      else:
        if self.target is not None:
          self.log.warn('replacing unanswered target cursor 0x%X', self.target.id)
        self.target = Target(self, pkt)

    elif isinstance(pkt, packets.CharacterAnimationPacket):
      assert self.lc
      # Just check that the object exists
      self.objects[pkt.serial]
      # "cmd" is which of the two animation packets it was: the core sends this older
      # one only to a client below 7.0.9.0, and the 0xE2 to everything newer
      self.brain.event(brain.Event(brain.Event.EVT_ANIMATION, cmd=pkt.cmd,
          serial=pkt.serial, action=pkt.action, frames=pkt.frames, repeat=pkt.repeat,
          delay=pkt.delay))

    elif isinstance(pkt, packets.PromptPacket):
      assert self.lc
      # the ascii twin of the unicode prompt below, and answered the same way:
      # RequestInput() suspends the script that raised it until this goes back
      if not self.next_dialog_reply.pop('prompt', {}).get('skip', 0):
        reply = self.next_prompt_reply
        self.next_prompt_reply = None
        po = packets.PromptPacket()
        po.fill(pkt.serial, pkt.msgid, 'typed by the client' if reply is None else reply)
        self.queue(po)
      self.brain.event(brain.Event(brain.Event.EVT_PROMPT, serial=pkt.serial,
          msgid=pkt.msgid, unicode=False))

    elif isinstance(pkt, packets.UnicodePromptPacket):
      assert self.lc
      # RequestInputUC suspends the script that raised the prompt until this is answered,
      # so the client always answers: what the prompt_reply todo armed, or a fixed line.
      # An empty text is how a real client cancels. A test that holds the prompt open arms a
      # skip through the dialog_reply todo.
      if not self.next_dialog_reply.pop('prompt', {}).get('skip', 0):
        reply = self.next_prompt_reply
        self.next_prompt_reply = None
        po = packets.UnicodePromptPacket()
        po.fill(pkt.serial, pkt.msgid, 'typed by the client' if reply is None else reply)
        self.queue(po)
      self.brain.event(brain.Event(brain.Event.EVT_PROMPT, serial=pkt.serial,
          msgid=pkt.msgid, unicode=True))

    elif isinstance(pkt, packets.QuestArrowPacket):
      assert self.lc
      self.brain.event(brain.Event(brain.Event.EVT_QUEST_ARROW, active=pkt.active,
          x=pkt.x, y=pkt.y, arrowid=pkt.arrowid))

    elif isinstance(pkt, packets.MultiPlacementPacket):
      assert self.lc
      # kept so placeMulti() can answer it: the script that asked for the cursor is
      # suspended until a 0x6C carrying this same cursor id comes back
      self.multi_placement = {'cursorid': pkt.cursorid, 'multiid': pkt.multiid}
      self.brain.event(brain.Event(brain.Event.EVT_MULTI_PLACEMENT, allow=pkt.allow,
          cursorid=pkt.cursorid, multiid=pkt.multiid, xoffset=pkt.xoffset,
          yoffset=pkt.yoffset, hue=pkt.hue))

    elif isinstance(pkt, packets.MenuPacket):
      assert self.lc
      # A menu blocks the script that opened it until it is answered, so the client always
      # answers: the first entry, or what the next_menu_choice todo armed. Nothing else in
      # this client picks an entry, so an unanswered menu would park the script for good.
      # A test that holds the menu open arms a skip through the dialog_reply todo.
      if not self.next_dialog_reply.pop('menu', {}).get('skip', 0):
        choice = self.next_menu_choice
        self.next_menu_choice = None
        po = packets.MenuResponsePacket()
        po.fill(pkt.serial, pkt.menuid, 1 if choice is None else int(choice),
                pkt.entries[0]['graphic'] if pkt.entries else 0)
        self.queue(po)
      self.brain.event(brain.Event(brain.Event.EVT_MENU, menuid=pkt.menuid,
          title=pkt.title, entries=pkt.entries))

    elif isinstance(pkt, packets.SeasonInfoPacket):
      assert self.lc
      # the packet calls them flag and sound: which season, and whether to start its music
      self.brain.event(brain.Event(brain.Event.EVT_SEASON, season=pkt.flag,
          playsound=pkt.sound))

    elif isinstance(pkt, packets.NewCharacterAnimationPacket):
      assert self.lc
      self.brain.event(brain.Event(brain.Event.EVT_ANIMATION, cmd=pkt.cmd,
          serial=pkt.serial, anim=pkt.anim, action=pkt.action, subaction=pkt.subaction))

    elif isinstance(pkt, packets.LoginCompletePacket):
      assert not self.lc
      assert self.player is not None
      self.lc = True
      # Send some initial info packets
      self.requestStatus()
      self.requestSkills()
      self.sendVersion()
      # Original client also sends this now
      # bf 00 0d 00 05 00 00 03 20 01 00 00 a7 - General info 0x05
      self.sendClientType()
      # Original client also sends this now, seems to also send it again later
      # 34 ed ed ed ed 04 00 45 dd f5 - Get Player status something
      self.sendLanguage()
      self.singleClick(self.player)
      self.sendVisualRange()

      # Start the brain
      self.brain.started.set()

    elif isinstance(pkt, packets.MoveAckPacket) or isinstance(pkt, packets.MoveRejectPacket):
      self.handleMovePacket(pkt)

    elif isinstance(pkt, packets.Unk32Packet):
      self.log.warn("Unknown 0x32 packet received")

    elif isinstance(pkt, packets.ControlAnimationPacket):
      assert self.lc
      self.log.info('Ignoring animation packet')

    elif (isinstance(pkt, packets.GraphicalEffectPacket) or
        isinstance(pkt, packets.GraphicalEffectExPacket)):
      assert self.lc
      # Both endpoints come with their own coordinates: an effect between two
      # objects is drawn where the packet says, not where the client last saw
      # the objects, so this is the whole of what the client is told.
      # The Ex packet carries everything the plain one does and then what only it
      # can say - a hue, a render mode, the 3d effect ids and a layer. Both are
      # reported the same way, with the Ex-only fields left out of the plain one,
      # so a case can tell which packet it was told by and check what it asked for.
      effect = dict(cmd=pkt.cmd, kind=pkt.direction, serial=pkt.serial,
          target=pkt.target, graphic=pkt.graphic, x=pkt.x, y=pkt.y, z=pkt.z,
          tx=pkt.tx, ty=pkt.ty, tz=pkt.tz, speed=pkt.speed, duration=pkt.duration,
          adjust=pkt.adjust, explode=pkt.explode)
      if isinstance(pkt, packets.GraphicalEffectExPacket):
        effect.update(hue=pkt.hue, rendermode=pkt.rendermode, effect3d=pkt.effect3d,
            effect3dexplode=pkt.effect3dexplode, effect3dsound=pkt.effect3dsound,
            itemid=pkt.itemid, layer=pkt.layer)
      self.brain.event(brain.Event(brain.Event.EVT_EFFECT, **effect))

    elif isinstance(pkt, packets.PlaySoundPacket):
      assert self.lc
      # mode 0 is the only one the core sends; the coordinates are where it is
      # played, which is what tells a private sound from one played at a place
      self.brain.event(brain.Event(brain.Event.EVT_SOUND, mode=pkt.mode,
          sound=pkt.model, x=pkt.x, y=pkt.y, z=pkt.z))

    elif isinstance(pkt, packets.PlayMidiPacket):
      assert self.lc
      self.brain.event(brain.Event(brain.Event.EVT_MUSIC, music=pkt.music))

    elif isinstance(pkt, packets.DamagePacket):
      assert self.lc
      self.brain.event(brain.Event(brain.Event.EVT_DAMAGE, serial=pkt.serial,
          damage=pkt.damage, cmd=pkt.cmd))

    elif isinstance(pkt, packets.BuffPacket):
      assert self.lc
      # the removal form carries nothing but the icon it takes away
      self.brain.event(brain.Event(brain.Event.EVT_BUFF, serial=pkt.serial,
          icon=pkt.icon, show=pkt.show, duration=pkt.duration, cl_name=pkt.cl_name,
          cl_descr=pkt.cl_descr, name_arguments=pkt.name_arguments,
          desc_arguments=pkt.desc_arguments))

    elif isinstance(pkt, packets.CharProfilePacket):
      assert self.lc
      self.brain.event(brain.Event(brain.Event.EVT_CHAR_PROFILE, serial=pkt.serial,
          title=pkt.title, utext=pkt.utext, etext=pkt.etext))

    elif isinstance(pkt, packets.SetWeatherPacket):
      # No 'assert self.lc' here or below: the core can send both of these
      # before login completes - check_region_changes() runs ahead of
      # login_complete() in start_client_char.
      self.log.debug('Weather %s severity %s aux %s', pkt.type, pkt.num, pkt.temp)
      if self.weather_events:
        # 'weather', not 'type': Event takes its own type as the first argument.
        self.brain.event(brain.Event(brain.Event.EVT_WEATHER, weather=pkt.type,
            num=pkt.num, temp=pkt.temp))

    elif isinstance(pkt, packets.OverallLightLevelPacket):
      self.log.debug('Light level %s', pkt.level)
      if self.weather_events:
        self.brain.event(brain.Event(brain.Event.EVT_LIGHT, level=pkt.level))

    elif isinstance(pkt, packets.SendSkillsPacket):
      self.brain.event(brain.Event(brain.Event.EVT_SKILLS, skills=pkt.skills))
    elif isinstance(pkt, packets.NewSubServerPacket):
      self.brain.event(brain.Event(brain.Event.EVT_NEW_SUBSERVER))
      self.log.info('Ignoring new subserver packet')
    elif isinstance(pkt, packets.SmoothBoatPacket):
      self.handleSmoothBoatPacket(pkt)
    elif isinstance(pkt, packets.MoveItemRejectedPacket):
      self.brain.event(brain.Event(brain.Event.EVT_MOVE_ITEM_REJECTED, reason=pkt.reason))
    elif isinstance(pkt, packets.ApproveDropItemPacket):
      self.brain.event(brain.Event(brain.Event.EVT_DROP_APPROVED))
    elif isinstance(pkt, packets.HealthBarStatusUpdate):
      self.brain.event(brain.Event(brain.Event.EVT_HEALTH_BAR, serial=pkt.serial,
          color=pkt.color, flags=pkt.flags))
    elif isinstance(pkt, packets.StatusBarInfoPacket):
      self.handleStatusBar(pkt)
    elif isinstance(pkt, (packets.CompressedGumpPacket, packets.SendGumpDialogPacket)):
      self.handleGump(pkt)
    elif isinstance(pkt, packets.VendorSellListPacket):
      self.brain.event(brain.Event(brain.Event.EVT_VENDOR_SELL_LIST, serial=pkt.serial,
        items=pkt.items))
    elif isinstance(pkt, packets.OpenBookPacket):
      # A book the server opened. Its pages follow in their own packet, and only if it can be
      # written in - a read-only book is expected to be turned page by page.
      self.brain.event(brain.Event(brain.Event.EVT_BOOK, serial=pkt.serial, title=pkt.title,
        author=pkt.author, writable=pkt.writable, npages=pkt.npages))
    elif isinstance(pkt, packets.BookPagePacket):
      self.brain.event(brain.Event(brain.Event.EVT_BOOK_PAGE, serial=pkt.serial, pages=pkt.pages,
        pagedata=[[page, lines] for page, lines in pkt.pagedata]))
    elif isinstance(pkt, packets.TextEntryGumpPacket):
      self.handleTextEntry(pkt)
    elif isinstance(pkt, packets.SelectColorPacket):
      self.handleSelectColor(pkt)
    elif isinstance(pkt, packets.ResurrectMenuPacket):
      self.handleResurrectMenu(pkt)
    elif isinstance(pkt, packets.WornItemPacket):
      self.handleWornItemPacket(pkt)
      self.log.info("wornitem item: %s mobile: %s", self.objects[pkt.serial], self.objects[pkt.mobile])
    elif isinstance(pkt, packets.MultipleNewObjectInfoPacket):
      for obj in pkt.packets:
        self.handleObjectInfoPacket(obj)
    elif isinstance(pkt, packets.VisualRangePacket):
      self.view_range = pkt.visualrange
      self.log.info("update view range to %s", self.view_range)
    elif isinstance(pkt, packets.MegaClilocRevPacket):
      # The server telling us a cached tooltip is out of date. Raised without looking the object
      # up, because the interesting case is exactly the one we may not be holding: something in a
      # container that stands nowhere.
      self.brain.event(brain.Event(brain.Event.EVT_OBJ_REVISION,
        serial = pkt.serial, revision = pkt.revision, cmd = pkt.cmd))
    elif isinstance(pkt, packets.AOSTooltipPacket):
      self.brain.event(brain.Event(brain.Event.EVT_AOS_TOOLTIP, serial = pkt.serial, text=pkt.text))

    elif isinstance(pkt, packets.TooltipTextPacket):
      assert self.lc
      self.brain.event(brain.Event(brain.Event.EVT_TOOLTIP, serial=pkt.serial, text=pkt.text))

    elif isinstance(pkt, packets.OpenUrlPacket):
      assert self.lc
      self.log.info("Asked to open %s", pkt.url)
      self.brain.event(brain.Event(brain.Event.EVT_OPEN_URL, url=pkt.url))
    elif isinstance(pkt, packets.EnableFeaturesPacket):
      self.features = pkt.features
    elif isinstance(pkt, packets.OpenPaperdollPacket):
      self.brain.event(brain.Event(brain.Event.EVT_OPEN_PAPERDOLL, serial = pkt.serial, text=pkt.text, flags=pkt.flags))
    elif isinstance(pkt, packets.SecureTradingPacket):
      self.handleSecureTradingPacket(pkt)
    elif isinstance(pkt, packets.MapPacket):
      # MapNewPacket is a MapPacket, so this arm takes both 0x90 and 0xf5
      self.log.info("Map 0x%X: %d,%d-%d,%d on a %dx%d gump, facet %s",
          pkt.serial, pkt.xwest, pkt.ynorth, pkt.xeast, pkt.ysouth,
          pkt.gumpwidth, pkt.gumpheight, pkt.facetid)
      self.maps[pkt.serial] = pkt
      self.brain.event(brain.Event(brain.Event.EVT_MAP, serial=pkt.serial,
        gumpart=pkt.gumpart, xwest=pkt.xwest, ynorth=pkt.ynorth, xeast=pkt.xeast,
        ysouth=pkt.ysouth, gumpwidth=pkt.gumpwidth, gumpheight=pkt.gumpheight,
        facetid=pkt.facetid))
    elif isinstance(pkt, packets.MapPinPacket):
      self.brain.event(brain.Event(brain.Event.EVT_MAP_PIN, serial=pkt.serial,
        action=pkt.type, pinidx=pkt.pinidx, x=pkt.x, y=pkt.y))
    elif isinstance(pkt, packets.CustomHouseDesignPacket):
      self.log.info("House 0x%X design rev %d: %d tiles in %d planes",
          pkt.serial, pkt.revision, pkt.numtiles, pkt.planecount)
      self.brain.event(brain.Event(brain.Event.EVT_HOUSE_DESIGN, serial=pkt.serial,
        revision=pkt.revision, numtiles=pkt.numtiles, planecount=pkt.planecount,
        planes=pkt.planes, tiles=pkt.tiles))
    elif isinstance(pkt, packets.RejectCharacterLogonPacket):
      # The idle warning. Nothing waits on it.
      self.log.info("server refused the character: reason %d", pkt.reason)
    elif isinstance(pkt, packets.KREncryptionResponsePacket):
      self.log.info("server answered a KR encryption request")
    elif isinstance(pkt, packets.MobAttributesPacket):
      # A party member's vitals, scaled to 1000. Nothing waits on it; named so it is
      # not logged as unhandled.
      self.log.info("party vitals for 0x%X: %d/%d hits", pkt.serial,
          pkt.hits_current, pkt.hits_max)
    else:
      self.log.warning("Unhandled packet %s", pkt.__class__)

  @status('game')
  def handleSecureTradingPacket(self, pkt):
    ''' Handles the secure trade window packet '''
    if pkt.action == packets.SecureTradingPacket.ACTION_INIT:
      self.log.info("Trade with 0x%X opened, containers 0x%X and 0x%X",
          pkt.serial, pkt.cont1, pkt.cont2)
      # The two containers are also announced by an own AddItemToContainerPacket
      # each, but that one carries no hint about which side it belongs to
      self.trade = pkt.serial
      own = self.getContainer(pkt.cont1)
      own.parent = self.player
      self.player.tradecont = own
      other = self.objects.get(pkt.serial)
      if isinstance(other, Mobile):
        theirs = self.getContainer(pkt.cont2)
        theirs.parent = other
        other.tradecont = theirs
    elif pkt.action == packets.SecureTradingPacket.ACTION_CANCEL:
      self.log.info("Trade closed, container 0x%X", pkt.serial)
      other = self.objects.get(self.trade)
      if isinstance(other, Mobile):
        other.tradecont = None
      self.trade = None
      self.player.tradecont = None
    elif pkt.action == packets.SecureTradingPacket.ACTION_STATUS:
      self.log.info("Trade status, container 0x%X: %d %d", pkt.serial, pkt.cont1, pkt.cont2)
    elif pkt.action == packets.SecureTradingPacket.ACTION_UPDATE_GOLD:
      self.log.info("Trade offer of the other side, container 0x%X: %d gold, %d platinum",
          pkt.serial, pkt.cont1, pkt.cont2)
    elif pkt.action == packets.SecureTradingPacket.ACTION_UPDATE_LEDGER:
      self.log.info("Trade balance, container 0x%X: %d gold, %d platinum",
          pkt.serial, pkt.cont1, pkt.cont2)

    self.brain.event(brain.Event(brain.Event.EVT_TRADE, action=pkt.action,
        serial=pkt.serial, cont1=pkt.cont1, cont2=pkt.cont2, name=pkt.name))

  def getContainer(self, serial):
    ''' Returns the container with the given serial, creating or upgrading it
        when the server has not drawn it as an item before
    '''
    obj = self.objects.get(serial)
    if obj is None:
      obj = Container(self)
      obj.serial = serial
      self.objects[serial] = obj
    elif not isinstance(obj, Container):
      obj.upgradeToContainer()
    return obj

  def addItemToContainer(self, it):
    '''! Adds an item to a container, from the dictionary form of an
    AddItem(s)ToContainerPacket

    The parent is not always an item the client already knows: a secure trade
    container is announced as an item inside the *mobile* it belongs to, and it
    is the first the client hears of it, see send_trade_container() in the core.
    Both trade containers are announced before the trade window packet is, and
    the mobile on the other side of the trade may be out of sight, so an unknown
    parent is treated as that same case.
    '''
    parent = self.objects.get(it['container'])
    if parent is not None and not isinstance(parent, Mobile):
      self.getContainer(it['container']).addItem(it)
      return

    # The item is a container of its own, hanging off a mobile
    cont = self.getContainer(it['serial'])
    cont.graphic = it['graphic']
    cont.color = it['color']
    if parent is None:
      self.log.info("Container 0x%X belongs to the unknown 0x%X",
          cont.serial, it['container'])
      return
    cont.parent = parent
    parent.tradecont = cont
    self.log.info("Mobile 0x%X got container 0x%X", parent.serial, cont.serial)

  @status('game')
  def handleCharLocaleBodyPacket(self, pkt):
    assert not self.lc

    assert self.player is None
    self.player = Player(self)

    assert self.player.serial is None
    self.player.serial = pkt.serial
    assert self.player.graphic is None
    self.player.graphic = pkt.bodyType
    assert self.player.x is None
    self.player.x = pkt.x
    assert self.player.y is None
    self.player.y = pkt.y
    assert self.player.z is None
    self.player.z = pkt.z
    assert self.player.facing is None
    self.player.facing = pkt.facing
    assert self.width is None
    self.width = pkt.widthM8 + 8
    assert self.height is None
    self.height = pkt.height

    assert self.player.serial not in self.objects.keys()
    self.objects[self.player.serial] = self.player

    self.log.info("Realm size: %d,%d", self.width, self.height)
    self.log.info("You are 0x%X and your graphic is 0x%X", self.player.serial, self.player.graphic)
    self.log.info("Position: %d,%d,%d facing %d", self.player.x, self.player.y, self.player.z, self.player.facing)

  @status('game')
  def handleDrawGamePlayerPacket(self, pkt):
    assert self.player.serial == pkt.serial

    if self.player.graphic != pkt.graphic:
      self.log.info("Your graphic changed from 0x%X to 0x%X", self.player.graphic, pkt.graphic)
      self.player.graphic = pkt.graphic

    # The core telling the player where it really is, and the only facing update
    # it ever gets: the one thing handleMovePacket's guess can resync against.
    resync = ( self.player.x != pkt.x or self.player.y != pkt.y
        or self.player.z != pkt.z or self.player.facing != pkt.direction )
    if resync:
      self.log.info("Position corrected: %s,%s,%s facing %s -> %d,%d,%d facing %d",
          self.player.x, self.player.y, self.player.z, self.player.facing,
          pkt.x, pkt.y, pkt.z, pkt.direction)
    self.player.x = pkt.x
    self.player.y = pkt.y
    self.player.z = pkt.z
    self.player.facing = pkt.direction

    self.player.color = pkt.hue
    self.player.status = pkt.flag

    self.log.info("Your color is %d and your status is 0x%X", self.player.color, self.player.status)

  @status('game')
  @logincomplete
  def handleDrawObjectPacket(self, pkt):
    if pkt.serial in self.objects.keys():
      self.objects[pkt.serial].update(pkt)
      self.log.info("Refreshed mobile: %s", self.objects[pkt.serial])
      if pkt.serial == self.player.serial:
        self.brain.event(brain.Event(brain.Event.EVT_OWNCREATE))
    else:
      mob = Mobile(self, pkt)
      if not self.player.inRange(mob):
        self.log.info("Ignore out of range mobile %s", mob)
        return
      self.objects[mob.serial] = mob
      self.log.info("New mobile: %s", mob)
      self.brain.event(brain.Event(brain.Event.EVT_NEW_MOBILE, mobile=mob, pos=[mob.x,mob.y,mob.z,mob.facing],
                                   playerpos=[self.player.x,self.player.y,self.player.z]))
      # Auto single click for new mobiles
      self.singleClick(mob)

  @status('game')
  @logincomplete
  def handleObjectInfoPacket(self, pkt):
    if pkt.serial in self.objects.keys():
      self.objects[pkt.serial].update(pkt)
      if not self.disable_item_logging:
        self.log.info("Refresh item: %s", self.objects[pkt.serial])
      # An item the client already knows is updated in place and would otherwise be
      # silent, so nothing could tell a re-send apart from never having been sent.
      # UpdateItem() is exactly that re-send.
      self.brain.event(brain.Event(brain.Event.EVT_REFRESH_OBJ, serial=pkt.serial,
          graphic=pkt.graphic, color=self.objects[pkt.serial].color, cmd=pkt.cmd))
    else:
      item = Item(self, pkt)
      if not self.player.inRange(item):
        self.log.info("Ignore out of range item %s (self: %s)", item, self.player)
        # Reported rather than only logged: being told about an object that is nowhere near us is
        # a server-side mistake, and a test has no other way to see it -- the object is dropped
        # here, so it never reaches self.objects or list_objects.
        self.brain.event(brain.Event(brain.Event.EVT_OUT_OF_RANGE_OBJ, serial=item.serial,
                                     pos=[item.x,item.y,item.z],
                                     playerpos=[self.player.x,self.player.y,self.player.z]))
        return
      if not self.disable_item_logging:
        self.log.info("New item: %s", item)
      self.objects[item.serial] = item
      if not self.disable_item_logging:
        self.brain.event(brain.Event(brain.Event.EVT_NEW_ITEM, item=item, pos=[item.x,item.y,item.z,item.facing],
                                     playerpos=[self.player.x,self.player.y,self.player.z], cmd=pkt.cmd))

  @status('game')
  @logincomplete
  def handleUpdateVitalPacket(self, pkt, attrName, maxAttrName, eventId):
    if self.player.serial == pkt.serial:
      mob = self.player
    else:
      mob = self.objects.get(pkt.serial)
      if mob is None:
        self.log.info("%s of unknown 0x%X", attrName.upper(), pkt.serial)
        self.brain.event(brain.Event(eventId, old=None, new=pkt.cur, serial=pkt.serial))
        return
    old = getattr(mob, attrName)
    setattr(mob, maxAttrName, pkt.max)
    setattr(mob, attrName, pkt.cur)
    cur = getattr(mob, attrName)
    if self.player.serial == pkt.serial:
      self.log.info("My %s: %d/%d", attrName.upper(), pkt.cur, pkt.max)
    else:
      self.log.info("0x%X's %s: %d/%d", pkt.serial, attrName.upper(), pkt.cur, pkt.max)
    self.brain.event(brain.Event(eventId, old=old, new=cur, serial=pkt.serial))

  @status('game')
  def handleGump(self, pkt):
    ''' A gump the server opened, compressed (0xdd) or not (0xb0): both carry the same
    layout commands and text lines, so both are answered the same way.

    The reply is normally decided by the gump itself - a layout mentioning "button" is
    answered with button 1, one mentioning "no_close" is not answered at all and is kept
    open for a later CloseGump. A test that needs more than that arms the next reply with
    the gump_reply todo first, and that armed reply wins over both.
    '''
    reply = self.next_gump_reply
    self.next_gump_reply = None
    if reply is not None:
      po = packets.CloseGumpResponsePacket()
      po.fill(pkt.serial, pkt.gumpid, reply.get('button', 0),
              switches = reply.get('switches', None), texts = reply.get('texts', None),
              short = reply.get('short', False),
              claim_switches = reply.get('claim_switches', None),
              claim_texts = reply.get('claim_texts', None))
      self.queue(po)
    else:
      has_button = any(['button' in c for c in pkt.commands])
      no_close = any(['no_close' in c for c in pkt.commands])
      if not no_close:
        po = packets.CloseGumpResponsePacket()
        po.fill(pkt.serial, pkt.gumpid,1 if has_button else 0)
        self.queue(po)
      else:
        self.gumps.append(pkt.gumpid)
    # which of the two packets it came in: the core picks the compressed 0xDD for anything
    # newer than a 5.0 client, and only an old one is sent the 0xB0
    self.brain.event(brain.Event(brain.Event.EVT_GUMP, cmd=pkt.cmd, commands=pkt.commands,
        texts=pkt.texts))

  @status('game')
  def handlePopup(self, pkt):
    ''' A pop-up menu. The script that opened it is blocked until an entry is picked, so the
    first one is picked unless the test armed something else. A tag of 0, or a serial that is
    not the object the menu is above, are both answers the core treats as no answer at all. '''
    reply = self.next_dialog_reply.pop('popup', {})
    if not reply.get('skip', 0):
      tag = reply.get('tag', pkt.entries[0][0] if pkt.entries else 0)
      self.popupSelect(reply.get('serial', pkt.serial), tag)
    self.brain.event(brain.Event(brain.Event.EVT_POPUP, serial=pkt.serial, format=pkt.format,
      entries=pkt.entries))

  @status('game')
  def handleTextEntry(self, pkt):
    ''' A text entry dialog. The script that opened it is blocked until this is answered, so
    there is always a reply - "ok" unless the test armed something else. '''
    reply = self.next_dialog_reply.pop('textentry', {})
    if reply.get('skip', 0):
      # Left unanswered on purpose, which parks the script that opened it - the only way to
      # have one of these already pending when the next is asked for.
      self.brain.event(brain.Event(brain.Event.EVT_TEXT_ENTRY, text=pkt.text, text2=pkt.text2,
        cancel=pkt.cancel, style=pkt.style, maximum=pkt.maximum))
      return
    po = packets.TextEntryResponsePacket()
    po.fill(pkt.serial, reply.get('text', 'ok'),
            retcode = reply.get('retcode', packets.TextEntryResponsePacket.RETCODE_OKAY),
            terminated = bool(reply.get('terminated', 1)),
            claim_datalen = reply.get('claim_datalen', None),
            raw = reply.get('raw', None))
    self.queue(po)
    self.brain.event(brain.Event(brain.Event.EVT_TEXT_ENTRY, text=pkt.text, text2=pkt.text2,
      cancel=pkt.cancel, style=pkt.style, maximum=pkt.maximum))

  @status('game')
  def handleSelectColor(self, pkt):
    ''' The dye window, answered with a colour inside the range the core accepts unless the
    test armed one outside it. '''
    reply = self.next_dialog_reply.pop('color', {})
    if reply.get('skip', 0):
      self.brain.event(brain.Event(brain.Event.EVT_SELECT_COLOR, serial=pkt.serial,
        graphic=pkt.graphic))
      return
    po = packets.SelectColorPacket()
    po.fill(pkt.serial, reply.get('color', 5))
    self.queue(po)
    self.brain.event(brain.Event(brain.Event.EVT_SELECT_COLOR, serial=pkt.serial,
      graphic=pkt.graphic))

  @status('game')
  def handleResurrectMenu(self, pkt):
    ''' The resurrect menu, answered with the choice the test armed. '''
    reply = self.next_dialog_reply.pop('resurrect', {})
    if reply.get('skip', 0):
      self.brain.event(brain.Event(brain.Event.EVT_RESURRECT_MENU, choice=pkt.choice))
      return
    po = packets.ResurrectMenuPacket()
    po.fill(reply.get('choice', packets.ResurrectMenuPacket.CHOICE_INSTARES))
    self.queue(po)
    self.brain.event(brain.Event(brain.Event.EVT_RESURRECT_MENU, choice=pkt.choice))

  def handlePingPacket(self, pkt):
    ''' Answers a barrier ping, or drops an echo nobody is waiting for.

    Not gated on the login being complete: the barrier has to work as soon as a
    client can send anything at all.
    '''
    token = None
    if self._syncPending and self._syncPending[0][0] == pkt.seq:
      token = self._syncPending.popleft()[1]
    elif any(cookie == pkt.seq for cookie, _ in self._syncPending):
      # The core answers 0x73 in order, so this cannot happen. Resynchronise and say so,
      # rather than wedge every later barrier.
      skipped = 0
      while self._syncPending:
        cookie, waiting = self._syncPending.popleft()
        if cookie == pkt.seq:
          token = waiting
          break
        skipped += 1
      self.log.error("ping 0x%02x answered out of order, %d barrier(s) skipped",
                     pkt.seq, skipped)
    if token is None:
      # The keep-alive's ping, or a barrier its script gave up on. Harmless.
      self.log.debug("ping 0x%02x came back with nobody waiting for it", pkt.seq)
      return
    self.brain.event(brain.Event(brain.Event.EVT_SYNC, token=token))

  @status('game')
  def handleStatusBar(self, pkt):
    # Creating a character brings a status bar in before the login is complete - the new character
    # is given its vitals while it is still being dressed - so this one is not gated on the login
    # having finished, and takes a status bar for somebody it has not been told about yet.
    if self.player is not None and self.player.serial == pkt.serial:
      mob = self.player
    else:
      mob = self.objects.get(pkt.serial)
    if mob is None:
      self.log.info("Status of unknown 0x%X", pkt.serial)
    else:
      mob.hp = pkt.hp
      mob.maxhp = pkt.maxhp
      # attackable items only get the short form, without any vitals
      if hasattr(pkt, 'stam'):
        mob.stam = pkt.stam
        mob.maxstam = pkt.maxstam
        mob.mana = pkt.mana
        mob.maxmana = pkt.maxmana
    # TODO rest..
    self.brain.event(brain.Event(brain.Event.EVT_STATUS_BAR, serial=pkt.serial,
      name=pkt.name, hp=pkt.hp, maxhp=pkt.maxhp, flag=pkt.flag))

  @status('game')
  def handleGeneralInfoPacket(self, pkt):
    if pkt.sub == packets.GeneralInfoPacket.SUB_CURSORMAP:
      self.cursor = pkt.cursor
    elif pkt.sub == packets.GeneralInfoPacket.SUB_FASTWALK:
      keys = list(pkt.keys[:self.FASTWALK_SLOTS])
      self.fastwalk = keys + [0] * ( self.FASTWALK_SLOTS - len(keys) )
    elif pkt.sub == packets.GeneralInfoPacket.SUB_ADDFWKEY:
      # One key back for a move the server accepted
      self.pushFastwalk(pkt.key)
    elif pkt.sub == packets.GeneralInfoPacket.SUB_MAPDIFF:
      pass
    elif pkt.sub == packets.GeneralInfoPacket.SUB_PARTY:
      self.brain.event(brain.Event(brain.Event.EVT_PARTY, partycmd=pkt.partycmd,
        serial=pkt.serial, members=pkt.members, msg=pkt.msg))
    elif pkt.sub == packets.GeneralInfoPacket.SUB_SPELLBOOK:
      self.brain.event(brain.Event(brain.Event.EVT_SPELLBOOK, serial=pkt.serial,
        graphic=pkt.graphic, firstspell=pkt.firstspell, contents=pkt.contents))
    elif pkt.sub == packets.GeneralInfoPacket.SUB_HOUSE_REV:
      self.brain.event(brain.Event(brain.Event.EVT_HOUSE_REV, serial=pkt.serial,
        revision=pkt.rev))
    elif pkt.sub == packets.GeneralInfoPacket.SUB_CUSTOMHOUSE:
      editing = pkt.action == packets.GeneralInfoPacket.CUSTOMHOUSE_BEGIN
      self.house = pkt.serial if editing else None
      self.brain.event(brain.Event(brain.Event.EVT_HOUSE_EDIT, serial=pkt.serial,
        action=pkt.action, editing=editing))
    elif pkt.sub == packets.GeneralInfoPacket.SUB_CLOSEGUMP:
      if pkt.gumpid in self.gumps:
        self.gumps.remove(pkt.gumpid)
        self.brain.event(brain.Event(brain.Event.EVT_GUMP, gumpid=pkt.gumpid,buttonid=pkt.buttonid))
      else:
        self.log.warn("non-open gumpid %s should close", pkt.gumpid)
    elif pkt.sub == packets.GeneralInfoPacket.SUB_POPUP_DISPLAY:
      self.handlePopup(pkt)
    elif pkt.sub == packets.GeneralInfoPacket.SUB_CLOSEWINDOW:
      self.brain.event(brain.Event(brain.Event.EVT_CLOSE_WINDOW,
        windowtype=pkt.windowtype, serial=pkt.serial))
    elif pkt.sub == packets.GeneralInfoPacket.SUB_DAMAGE:
      self.brain.event(brain.Event(brain.Event.EVT_DAMAGE, serial=pkt.serial,
          damage=pkt.damage, cmd=pkt.cmd))
    elif pkt.sub == packets.GeneralInfoPacket.SUB_MEGACLILOC:
      # the revision of a tooltip, as a client before 5.0.0.0 is told it instead of the 0xDC
      self.brain.event(brain.Event(brain.Event.EVT_OBJ_REVISION,
        serial = pkt.serial, revision = pkt.revision, cmd = pkt.cmd))
    elif pkt.sub == packets.GeneralInfoPacket.SUB_RACECHANGER:
      # The server offering the race changer. Nothing is blocked on it - the answer is a
      # race_change todo whenever the test is ready to send one.
      self.brain.event(brain.Event(brain.Event.EVT_RACE_CHANGER,
        gender=pkt.gender, race=pkt.race))
    else:
      self.log.warn("Unhandled GeneralInfo subpacket 0x%X", pkt.sub)

  @status('game')
  @logincomplete
  def handleMovePacket(self, pkt):
    if isinstance(pkt, packets.MoveAckPacket):
      ack = True
    else:
      ack = False

    # Match the first move awaiting an ack.
    if not self.unmoves:
      raise RuntimeError(
          "server {} move {} that was never requested".format(
              'acknowledged' if ack else 'rejected', pkt.sequence))
    mpkt = self.unmoves.popleft()
    if mpkt.sequence != pkt.sequence:
      raise RuntimeError(
          "server answered move {} while move {} was the one outstanding".format(
              pkt.sequence, mpkt.sequence))

    if not ack:
      # Reset sequence counter after a reject
      self.moveid = -1
      # The core drops the requests in flight, so forget them too.
      self.unmoves.clear()

    oldx = self.player.x
    oldy = self.player.y
    oldz = self.player.z
    oldfacing = self.player.facing

    if ack:
      # Need to calculate (guess) the new position, since this
      # packets does not cointain position information. A request whose
      # direction is not the one we face only turns on the spot. z comes from
      # the map and cannot be guessed, so it is kept until a 0x20 corrects it.
      if mpkt.direction == self.player.facing:
        # Moving in front of me, doing one step
        if mpkt.direction == Direction.N:
          self.player.y -= 1
        elif mpkt.direction == Direction.NE:
          self.player.y -= 1
          self.player.x += 1
        elif mpkt.direction == Direction.E:
          self.player.x += 1
        elif mpkt.direction == Direction.SE:
          self.player.y += 1
          self.player.x += 1
        elif mpkt.direction == Direction.S:
          self.player.y += 1
        elif mpkt.direction == Direction.SW:
          self.player.y += 1
          self.player.x -= 1
        elif mpkt.direction == Direction.W:
          self.player.x -= 1
        elif mpkt.direction == Direction.NW:
          self.player.y -= 1
          self.player.x -= 1
      else:
        # Changing direction, just change facing
        self.player.facing = mpkt.direction
    else:
      # The reject packet has the position so it's easier
      self.player.x = pkt.x
      self.player.y = pkt.y
      self.player.z = pkt.z
      self.player.facing = pkt.direction

    self.brain.event(brain.Event(brain.Event.EVT_MOVED,
        oldx=oldx, oldy=oldy, oldz=oldz, oldfacing=oldfacing,
        x=self.player.x, y=self.player.y, z=self.player.z,
        facing=self.player.facing, ack=ack))

    # Handle the notoriety
    if ack and self.player.notoriety != pkt.notoriety:
      old = self.player.notoriety
      self.player.notoriety = pkt.notoriety
      self.brain.event(brain.Event(brain.Event.EVT_NOTORIETY,
          old=old, new=self.player.notoriety))

  @status('game')
  @logincomplete
  def handleSmoothBoatPacket(self, pkt):
    for obj in pkt.objs:
      if obj['serial'] in self.objects.keys():
        self.objects[obj['serial']].update(obj)
        if not self.disable_item_logging:
          self.log.info("Boat move item: %s", self.objects[obj['serial']])
    if pkt.serial in self.objects.keys():
      self.objects[pkt.serial].update({'x':pkt.x, 'y':pkt.y,'z':pkt.z})
      if not self.disable_item_logging:
        self.log.info("Boat move: %s", self.objects[pkt.serial])
        self.brain.event(brain.Event(brain.Event.EVT_BOAT_MOVED, boat=self.objects[pkt.serial]))

  @status('game')
  @logincomplete
  def handleWornItemPacket(self, pkt):
    if self.player.serial == pkt.mobile:
      mob = self.player
    else:
      mob = self.objects[pkt.mobile]

    mob.equip = mob.equip or {}

    serial = pkt.serial
    if serial in self.objects.keys():
      item = self.objects[serial]
    else:
      item = Item(self)
      item.serial = serial
      self.objects[serial] = item

    item.graphic = pkt.graphic
    item.color = pkt.color
    item.parent = mob

    if not self.disable_item_logging:
      self.log.info("Equip item %s on %s", item, mob)

    mob.equip[pkt.layer] = item

  @logincomplete
  def sendVersion(self, version=None):
    '''! Sends client version to server
    @param version string: what to claim to be, self.VERSION by default.
                           The core re-reads the version every time and only
                           ever adds client type flags, so a version sent after
                           login raises the client's feature level for good.
    '''
    po = packets.ClientVersionPacket()
    po.fill(self.VERSION if version is None else version)
    self.queue(po)

  @logincomplete
  def sayAscii(self, text, type=0, color=50, font=3):
    '''! Says something the way a client from before unicode did (0x03)
    @param text: what is said, as a string or as the bytes it is
    @param type int: one of the speech types the core knows
    @param color int
    @param font int
    '''
    po = packets.AsciiSpeechRequestPacket()
    po.fill(text, type, color, font)
    self.queue(po)

  @logincomplete
  def bulletinBoard(self, sub, body=b''):
    '''! Sends a bulletin board command (0x71), which the core only reports '''
    po = packets.BulletinBoardPacket()
    po.fill(sub, body)
    self.queue(po)

  @logincomplete
  def renameChar(self, serial, name):
    '''! Renames a mobile (0x75)
    @param serial int: who to rename. One that does not answer to this character
                       is refused out loud rather than ignored.
    @param name string: the new name
    '''
    po = packets.RenameCharPacket()
    po.fill(serial, name)
    self.queue(po)

  @logincomplete
  def requestAllNames(self, serial):
    '''! Asks for the name of one mobile (0x98) '''
    po = packets.AllNamesPacket()
    po.fill(serial)
    self.queue(po)

  @logincomplete
  def charProfile(self, serial, text=None):
    '''! Reads a character profile, or writes one when given a text (0xB8) '''
    po = packets.CharProfilePacket()
    po.fill(serial, text)
    self.queue(po)

  @logincomplete
  def chatButton(self, name=''):
    '''! Presses the paperdoll chat button (0xB5) '''
    po = packets.ChatButtonPacket()
    po.fill(name)
    self.queue(po)

  @logincomplete
  def ultimaMessenger(self, serial, serial2=0):
    '''! Sends the old mail system packet (0xBB), which the core only reports '''
    po = packets.UltimaMessengerPacket()
    po.fill(serial, serial2)
    self.queue(po)

  @logincomplete
  def unknownC4(self, serial, intensity=0):
    '''! Sends the 0xC4 the core reads, reports and does nothing else with '''
    po = packets.UnknownC4Packet()
    po.fill(serial, intensity)
    self.queue(po)

  @logincomplete
  def openUOStore(self):
    '''! Presses the UO store button (0xFA) '''
    po = packets.OpenUOStorePacket()
    po.fill()
    self.queue(po)

  @logincomplete
  def publicHouseContent(self, flag=1):
    '''! Sends the public house content packet (0xFB) '''
    po = packets.PublicHouseContentPacket()
    po.fill(flag)
    self.queue(po)

  @logincomplete
  def announceClientType(self, clienttype):
    '''! Announces what kind of client this is (0xE1)
    @param clienttype int: see ClientTypePacket.TYPE_ constants. This REPLACES
                           what the server believes the client is, so claiming
                           an old type lowers what the client is sent - the
                           version has to be claimed again afterwards.
    '''
    po = packets.ClientTypePacket()
    po.fill(clienttype)
    self.queue(po)

  @logincomplete
  def sendSeed(self, version=None, ip=(0,0,0,0)):
    '''! Sends the seed packet (0xEF), which carries the version as numbers
    @param version string: the version to claim, this client's own by default
    '''
    po = packets.SeedPacket()
    po.fill(list(ip), self.VERSION if version is None else version)
    self.queue(po)

  @logincomplete
  def worldmapQuery(self, sub, locations=None):
    '''! Asks where the party or the guild is (0xF0)
    @param sub int: see WorldmapQueryPacket.SUB_ constants
    @param locations int: whether a guild answer should carry positions
    '''
    po = packets.WorldmapQueryPacket()
    po.fill(sub, locations)
    self.queue(po)

  @logincomplete
  def generalInfo(self, sub, *args):
    '''! Sends a 0xBF subcommand
    @param sub int: see GeneralInfoPacket.SUB_ constants. A subcommand nothing
                    knows is sent as it is, which is how a test checks that the
                    core reads it and goes on to the next packet.
    @param *args: what that subcommand carries
    '''
    po = packets.GeneralInfoPacket()
    po.fill(sub, *args)
    self.queue(po)

  @logincomplete
  def requestTooltips(self, serials):
    '''! Asks for the tooltips of several objects at once (0xD6) '''
    po = packets.AOSTooltipPacket()
    po.fill(serials)
    self.queue(po)

  def requestTooltip(self, serial, lang='ENU'):
    '''! Asks for one object's tooltip (0xB6)

    The pre-AOS request, answered with the item's itemdesc Tooltip line rather
    than with the cliloc list 0xD6 brings back. Only an item has one: the core
    drops the request for a mobile.
    '''
    po = packets.RequestTooltipPacket()
    po.fill(serial, lang)
    self.queue(po)

  def resyncRequest(self):
    '''! Asks the server to send everything in range again (0x22)

    The answer is the player's own position followed by every mobile, item and
    multi in range, so a case waits on what it expects to be resent.
    '''
    po = packets.MoveAckPacket()
    po.fill()
    self.queue(po)

  def skillLock(self, skillid, lock):
    '''! Sets one skill's lock state (0x3A)
    @param skillid int: the skill, numbered as uoskills.cfg numbers it
    @param lock int: 0 up, 1 down, 2 locked
    '''
    po = packets.SendSkillsPacket()
    po.fill(skillid, lock)
    self.queue(po)

  def requestHelp(self):
    '''! Presses the help button (0x9B), which runs the shard's misc/help script '''
    po = packets.HelpRequestPacket()
    po.fill()
    self.queue(po)

  def getTip(self, lasttip=0, next=True):
    '''! Asks for a tip window (0xA7)
    @param lasttip int: the tip the client last saw
    @param next bool: True for the one after it, False for the one before

    The core walks its tips directory from there and wraps at either end.
    '''
    po = packets.GetTipPacket()
    po.fill(lasttip, next)
    self.queue(po)

  @logincomplete
  async def placeMulti(self, x, y, z=0, graphic=0, timeout=5):
    '''! Answers a multi placement cursor with a place to put it
    @param x int: where the multi goes
    @param y int
    @param z int
    @param graphic int: what the client says it targeted. The core does not trust it
                        and neither should a test.
    @return True when a cursor was there to answer

    The cursor arrives as a 0x99 of its own but is answered with the ordinary 0x6C,
    carrying the cursor id the 0x99 brought. This waits for the cursor rather than
    assuming it is already out: the script that raises it is suspended, so the todo
    that answers has to be armed first.
    '''
    if not await self.waitFor(lambda: self.multi_placement is not None, timeout):
      return False
    cursorid = self.multi_placement['cursorid']
    self.multi_placement = None
    po = packets.TargetCursorPacket()
    po.fill(po.LOCATION, cursorid, po.NEUTRAL, 0, x, y, z, graphic)
    self.queue(po)
    return True

  @logincomplete
  def answerTarget(self, serial, cursorid, type=0):
    '''! Answers a target cursor with the cursor id named (0x6C)
    @param serial int: what was picked
    @param cursorid int: which cursor is being answered. A cursor id the core is
                         not waiting for is read as a cancel, which is what a
                         test naming one of its own is checking; the ordinary
                         answer goes through Target.target(), which knows the id
                         of the cursor the client was actually shown.
    @param type int: see TargetCursorPacket, NEUTRAL by default
    '''
    po = packets.TargetCursorPacket()
    po.fill(po.OBJECT, cursorid, type, serial)
    self.queue(po)

  @logincomplete
  def rawPacket(self, data):
    '''! Puts caller supplied bytes on the game socket exactly as they are
    @param data: the whole packet - message type, length field and body - either
                 as a list of byte values or as a string of hex digits. Nothing
                 is validated or filled in.

    This is the last resort, for a packet that is deliberately wrong: one cut
    short, or one whose fields say something the packet does not carry. A packet
    that is merely one the client has no method for belongs in a method of its
    own - see the ones above.
    '''
    raw = bytes.fromhex(data) if isinstance(data, str) else bytes(int(b) & 0xff for b in data)
    self.log.info("raw packet 0x%0.2X, %d bytes", raw[0] if len(raw) else 0, len(raw))
    self.queue(raw)

  @logincomplete
  def sendVisualRange(self):
    ''' Sends visual range '''
    po = packets.VisualRangePacket()
    po.fill(self.view_range)
    self.queue(po)
 
  @logincomplete
  def sendLanguage(self):
    ''' Sends client lamguage to server, should not send it twice '''
    po = packets.GeneralInfoPacket()
    po.fill(po.SUB_LANG, self.LANG)
    self.queue(po)

  @logincomplete
  def sendClientType(self):
    ''' Sends client type flag, should be sent only once at login '''
    po = packets.GeneralInfoPacket()
    po.fill(po.SUB_LOGIN)
    self.queue(po)

  @logincomplete
  def requestSkills(self):
    ''' Requests skill info (0x3a packet) '''
    po = packets.GetPlayerStatusPacket()
    po.fill(po.TYP_SKILLS, self.player.serial)
    self.queue(po)

  @logincomplete
  def requestStatus(self, serial=None, type=None):
    ''' Requests basic status (0x11 packet) of the player or of a given object
    @param serial int: The object to ask about, the player itself when omitted
    @param type int: What to request, see GetPlayerStatusPacket.TYP_ constants.
                     Defaults to the basic status.
    '''
    po = packets.GetPlayerStatusPacket()
    po.fill(po.TYP_BASE if type is None else type,
            self.player.serial if serial is None else serial)
    self.queue(po)

  @logincomplete
  def singleClick(self, obj):
    ''' Sends a single click for the given object (Item/Mobile or serial) to server '''
    po = packets.SingleClickPacket()
    po.fill(obj if type(obj) == int else obj.serial)
    self.queue(po)

  @logincomplete
  def doubleClick(self, obj):
    ''' Sends a single click for the given object (Item/Mobile or serial) to server '''
    po = packets.DoubleClickPacket()
    po.fill(obj if type(obj) == int else obj.serial)
    self.queue(po)

  @logincomplete
  def attack(self, obj):
    ''' Sends an attack request for the given object (Item/Mobile or serial) to server '''
    po = packets.AttackRequestPacket()
    po.fill(obj if type(obj) == int else obj.serial)
    self.queue(po)

  @logincomplete
  def warMode(self, war):
    ''' Requests to enter/leave war mode '''
    po = packets.WarModePacket()
    po.fill(war)
    self.queue(po)

  @logincomplete
  def boat_move(self, serial, direction, speed):
    ''' Sends a boat move packet to server'''
    po = packets.GeneralInfoPacket()
    po.fill(po.SUB_BOATMOVE, serial, direction, speed)
    self.queue(po)

  @logincomplete
  def lift(self, obj, amount):
    ''' Sends a lift packet to server'''
    po = packets.LiftItemPacket()
    po.fill(obj if type(obj) == int else obj.serial, amount)
    self.queue(po)

  @logincomplete
  def drop(self, serial, x, y, z, dropped_on_serial, v1=False):
    ''' Sends a drop packet to server, in the pre-6.0.1.7 form if v1 is set'''
    po = packets.DropItemPacket()
    po.fill(serial, x, y, z, dropped_on_serial, v1)
    self.queue(po)

  @logincomplete
  def secureTrade(self, action, flag=0):
    '''! Accepts, un-accepts or cancels the running trade
    @param action int: one of the SecureTradingPacket.ACTION_* constants
    @param flag int: the accept flag, for ACTION_STATUS
    '''
    po = packets.SecureTradingPacket()
    po.fill(action, self.player.tradecont.serial if self.player.tradecont else 0, flag)
    self.queue(po)

  @logincomplete
  def secureTradeCurrency(self, gold, platinum=0):
    '''! Offers gold and platinum in the running trade, what the currency boxes of the
    trade window do on a 7.0.45.65 or newer client
    @param gold int: the gold to offer
    @param platinum int: the platinum to offer
    '''
    po = packets.SecureTradingPacket()
    po.fill(packets.SecureTradingPacket.ACTION_UPDATE_GOLD,
        self.player.tradecont.serial if self.player.tradecont else 0,
        gold=gold, platinum=platinum)
    self.queue(po)

  @logincomplete
  def gumpReply(self, gumpid, button=0, serial=None, **kwargs):
    ''' Answers a gump straight away, without one having to be open.

    @param gumpid int: the gump being answered, which the server is free not to know
    @param serial int: whose gump it is, the player by default
    @see packets.CloseGumpResponsePacket.fill for the rest
    '''
    po = packets.CloseGumpResponsePacket()
    po.fill(self.player.serial if serial is None else serial, gumpid, button, **kwargs)
    self.queue(po)

  @logincomplete
  def popupSelect(self, serial, entry_tag):
    ''' Picks an entry of a pop-up menu, or answers nothing with a tag of 0 '''
    po = packets.GeneralInfoPacket()
    po.fill(po.SUB_POPUP_SELECT, serial, entry_tag)
    self.queue(po)

  @logincomplete
  def bookPage(self, serial, page, lines=None):
    '''! Asks for a page of a book, or writes one
    @param lines list: the lines to write, or None to ask for the page instead
    '''
    po = packets.BookPagePacket()
    po.fill(serial, page, lines)
    self.queue(po)

  @logincomplete
  def bookTitle(self, serial, title, author):
    ''' Writes a book's title and author back to the server '''
    po = packets.OpenBookPacket()
    po.fill(serial, title, author)
    self.queue(po)

  @logincomplete
  def raceChange(self, bodyhue, hairid, hairhue, beardid, beardhue):
    ''' Sends the result of the character race changer gump to server '''
    po = packets.GeneralInfoPacket()
    po.fill(po.SUB_RACECHANGER, bodyhue, hairid, hairhue, beardid, beardhue)
    self.queue(po)

  @logincomplete
  def buy(self, vendor_serial, items):
    ''' Sends a buy packet to server
    @param items list: list of (layer, serial, amount) tuples
    '''
    po = packets.BuyItemsPacket()
    po.fill(vendor_serial, items)
    self.queue(po)

  @logincomplete
  def sell(self, vendor_serial, items):
    ''' Sends a sell packet to server
    @param items list: list of (serial, amount) tuples
    '''
    po = packets.SellItemsPacket()
    po.fill(vendor_serial, items)
    self.queue(po)

  @logincomplete
  def wear(self, item_serial, layer, player_serial):
    ''' Sends a wear item packet to server'''
    po = packets.WearItemPacket()
    po.fill(item_serial, layer, player_serial)
    self.queue(po)

  @logincomplete
  def say(self, text, font=3, color=0, tokens=None, type=None):
    ''' Say something, in unicode
    @param text string: Any unicode string
    @param font int: Font code, usually 3
    @param colot int: Font color, usually 0
    @param tokens list of ints
    @param type int: Speech type, see UnicodeSpeechRequestPacket.TYP_*,
                     normal speech when not given. Guild (0x0d) and alliance
                     (0x0e) chat are routed by the server to the guild instead
                     of to whoever is in range
    '''
    po = packets.UnicodeSpeechRequestPacket()
    po.fill(po.TYP_NORMAL if type is None else type, self.LANG, text, color, font, tokens)
    self.queue(po)

  @logincomplete
  def party(self, partycmd, *args):
    '''! Sends a party command
    @param partycmd int: one of the GeneralInfoPacket.PARTY_* constants
    @param *args: what that command carries, see GeneralInfoPacket.fill()
    '''
    po = packets.GeneralInfoPacket()
    po.fill(po.SUB_PARTY, partycmd, *args)
    self.queue(po)

  @logincomplete
  def castSpell(self, spellid, bookserial=None, select=False):
    '''! Asks to cast a spell
    @param spellid int: absolute spell number, 1-64 for magery and 101 upwards
                        for the other schools
    @param bookserial int: the book it is cast from. Without one the request
                           goes as the short form the core reads the id alone
                           out of; the core never looks at the serial either way
    @param select bool: send it as the spellbook gump's 0xbf sub 0x1c instead
                        of as a text command. That route carries the id as a
                        ushort, so it cannot ask for one above 0xffff
    '''
    if select:
      po = packets.GeneralInfoPacket()
      po.fill(po.SUB_SPELL_SELECT, spellid)
    else:
      po = packets.TextCommandPacket()
      if bookserial is None:
        po.fill(po.CMD_CASTSPELL2, str(spellid))
      else:
        po.fill(po.CMD_CASTSPELL1, '{} {}'.format(spellid, bookserial))
    self.queue(po)

  @logincomplete
  def useSkill(self, skillid):
    '''! Asks to use a skill, as the skill gump's buttons do
    @param skillid int: the skill id of uoskills.cfg
    '''
    po = packets.TextCommandPacket()
    po.fill(po.CMD_USESKILL, '{} 0'.format(skillid))
    self.queue(po)

  @logincomplete
  def openSpellbook(self):
    ''' Asks the server to open the spellbook the character is carrying '''
    po = packets.TextCommandPacket()
    po.fill(po.CMD_SPELLBOOK)
    self.queue(po)

  @logincomplete
  def houseCommand(self, sub, *args, serial=None):
    '''! Sends a custom house design command
    @param sub int: one of the CustomHouseCommandPacket.SUB_* constants
    @param *args: what that subcommand carries, see CustomHouseCommandPacket.fill()
    @param serial int: whose editing session to address. The player's own by
                       default - the core drops anything else as spoofed, which
                       is what a test asking for another serial is checking.
    '''
    po = packets.CustomHouseCommandPacket()
    po.fill(self.player.serial if serial is None else serial, sub, *args)
    self.queue(po)

  @logincomplete
  def mapPin(self, serial, type, pinidx=0, x=0, y=0):
    '''! Sends a map pin command
    @param serial int: the map to plot on. The core looks it up among the items
                       the player can reach and ignores anything else.
    @param type int: one of the MapPinPacket.TYPE_* constants
    @param pinidx int: which pin insert, change and remove address
    @param x int: gump pixel coordinates, not world ones
    @param y int
    '''
    po = packets.MapPinPacket()
    po.fill(serial, type, pinidx, x, y)
    self.queue(po)

  @logincomplete
  def move(self, dir):
    ''' Request the server to move one step in the given direction
    @param dir Direction: instance od the requested direction or int
    '''
    if isinstance(dir, Direction):
      pass
    elif isinstance(dir, int):
      dir = Direction(dir)
    else:
      raise ValueError('dir must be Direction or int')

    # Numbered and sent with no await between, so moves cannot be reordered.
    self.moveid += 1
    if self.moveid > 0xff:
      self.moveid = 1
    po = packets.MoveRequestPacket()
    po.fill(dir.id, self.moveid, self.popFastwalk())
    self.unmoves.append(po)
    self.queue(po)

  def pushFastwalk(self, key):
    ''' Puts a key back in the first free slot.

    First free in, first taken out - the queue is neither a stack nor a ring,
    which is what the client the protocol was read off does.
    '''
    for i, slot in enumerate(self.fastwalk):
      if not slot:
        self.fastwalk[i] = key
        return
    # All slots full: drop the key, as the real client does.
    self.log.debug('fastwalk queue full, dropping key 0x%X', key)

  def popFastwalk(self):
    '''! Takes the first key the queue holds, leaving its slot empty.
    @return int: the key, 0 when the queue is dry - which is what the server
                 reads as the client having outrun its acknowledgements
    '''
    for i, slot in enumerate(self.fastwalk):
      if slot:
        self.fastwalk[i] = 0
        return slot
    return 0

  @logincomplete
  async def waitForTarget(self, timeout=None):
    '''! Waits until a target cursor is requested and return it. If timeout is given, returns after timeout
    @param timeout float: Timeout, in seconds
    @return Target on success, None on timeout
    '''
    await self.waitFor(lambda: self.target is not None, timeout)
    return self.target

  @logincomplete
  async def waitForObject(self, serial, timeout=None):
    '''! Waits until the given serial is an object this client knows about

    @param serial int: The serial to wait for
    @param timeout float: Timeout, in seconds
    @return the object, None if it never turned up
    '''
    await self.waitFor(lambda: serial in self.objects, timeout)
    return self.objects.get(serial)

  @logincomplete
  def getAOSTooltip(self, serial, newpkt):
    ''' Sends a tooltip request packet to server'''
    if not newpkt:
      po = packets.GeneralInfoPacket()
      po.fill(po.SUB_MEGACLILOC, serial, 1)
    else:
        po = packets.AOSTooltipPacket()
        po.fill([serial])
    self.queue(po)

  ## Longest a waitFor() blocks before re-testing unprompted. Handlers signal, so
  ## this only bounds a lost signal.
  WAITFOR_SLICE = 0.1

  async def waitFor(self, cond, timeout=None):
    '''! Utility function, waits until a condition is satisfied or until timeout expires
    @return True when consition succeeds, False on timeout or once the client is gone

    The condition is state the loop writes, so this blocks on the pulse the loop
    raises once it has handled everything one read brought in. The deadline is
    computed once: a condition re-tested after a wakeup must not start the caller's
    timeout over.
    '''
    if cond():
      return True
    now = time.monotonic()
    deadline = now + timeout if timeout else None
    nextWarn = now + 5.0
    while True:
      if self.stopped.is_set():
        # Nobody is left to make the condition true.
        return False
      now = time.monotonic()
      slice = self.WAITFOR_SLICE
      if deadline is not None:
        remaining = deadline - now
        if remaining <= 0:
          return False
        slice = min(slice, remaining)
      elif now >= nextWarn:
        self.log.warning("Waiting for %s...", traceback.extract_stack(limit=2)[0])
        nextWarn = now + 5.0
      try:
        await asyncio.wait_for(self._stateChanged.wait(), slice)
      except asyncio.TimeoutError:
        pass
      if cond():
        return True

  def syncPing(self, token):
    ''' Sends a 0x73 carrying a cookie of this call's own, so the echo the core
    sends straight back can be matched to it.

    The core echoes the packet verbatim and unconditionally, and everything it had
    already queued for this client goes out ahead of it, so the echo arriving is a
    proof that nothing else was on its way - which is what the test scripts use it
    for it. Called from the brain, and the cookie is registered before the packet
    goes out, so an echo can never arrive with nothing to match it against.
    '''
    self._syncCookie = self._syncCookie % 255 + 1
    cookie = self._syncCookie
    self._syncPending.append((cookie, token))
    po = packets.PingPacket()
    po.fill(cookie)
    self.queue(po)

  def queue(self, data):
    '''! Sends a packet.

    What the server reads is the order queue() was called in, whether the caller
    was the loop itself or the brain.
    '''
    self.net.write(data)

  def addTodo(self, todo):
    ''' Gives the loop something to do, behind whatever it has already been sent '''
    self._inbox.put_nowait(todo)

  def processTodo(self, todo):
    '''! Runs one todo from the brain.
    @return bool: False once the client has been told to stop
    '''
    if todo.type == brain.Event.EVT_EXIT:
      return False
    elif todo.type == brain.Event.EVT_LIST_OBJS:
      if hasattr(todo, 'parent') and todo.parent in self.objects:
        parent = self.objects[todo.parent]
        # No contents yet, or a parent that is no container: an empty listing.
        if isinstance(parent, Container) and parent.content:
          objs = { item.serial: item for item in parent.content }
        else:
          objs = {}
      else:
        objs = self.objects.copy()
      self.brain.event(brain.Event(brain.Event.EVT_LIST_OBJS, objs = objs))
    elif todo.type == brain.Event.EVT_LIST_EQUIPPED_ITEMS:
      owner = self.objects[todo.serial] if todo.serial in self.objects else None
      self.brain.event(brain.Event(brain.Event.EVT_LIST_EQUIPPED_ITEMS, owner = owner))
    elif todo.type == brain.Event.EVT_DISABLE_ITEM_LOGGING:
      self.disable_item_logging = todo.value
      self.brain.event(brain.Event(brain.Event.EVT_DISABLE_ITEM_LOGGING))
    else:
      raise NotImplementedError("Unknown todo event {}".format(todo.type))
    return True

  async def receive(self, expect=None, timeout=None):
    '''! Receives next packet from the server, for the login handshake only
    @param expect Packet/list: If given, throws an exception if packet
                               is not in the expected list/tuple
    @param timeout float: how long to wait, LOGIN_TIMEOUT by default
    @return Packet
    @throws UnexpectedPacketError, LoginTimeoutError
    '''
    # One reader per connection: the framers in net.py keep state across reads.
    assert self._reader is None, "receive() after start(): the reader task owns the stream"
    wait = self.LOGIN_TIMEOUT if timeout is None else timeout
    try:
      pkt = await asyncio.wait_for(self.net.recv(), wait)
    except asyncio.TimeoutError:
      raise LoginTimeoutError(
          "the server sent nothing for {}s while {}".format(wait, self.status)) from None

    if expect and not isinstance(expect, tuple) and not isinstance(expect, list):
      expect = (expect, )

    if expect and pkt.cmd not in [x.cmd for x in expect]:
      err = "Expecting "
      if len(expect) == 1:
        err += "0x%0.2X packet" % expect[0].cmd
      else:
        err += "one of %s packets" % '/'.join(["0x%0.2X"%x.cmd for x in expect])
      err += ", got 0x%0.2X instead" % pkt.cmd
      raise UnexpectedPacketError(err)

    return pkt



class StatusError(Exception):
  pass


class LoginTimeoutError(Exception):
  pass


class UnexpectedPacketError(Exception):
  pass


class LoginDeniedError(Exception):

  def __init__(self, code):
    self.code = code
    if code == 0x00:
      mex = "Incorrect name or password"
    elif code == 0x01:
      mex = "Someone is already using this account"
    elif code == 0x02:
      mex = "Your account has been blocked"
    elif code == 0x03:
      mex = "Your account credentials are invalid"
    elif code == 0x04:
      mex = "Communication problem"
    elif code == 0x05:
      mex = "The IGR concurrency limit has been met"
    elif code == 0x06:
      mex = "The IGR time limit has been met"
    elif code == 0x07:
      mex = "General IGR authentication failure"
    else:
      mex = "Unknown reason {:02X}".format(code)
    super().__init__(mex)
