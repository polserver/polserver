<?php $ext = $offline ? 'html' : 'php'; $uoem = $offline ? 'uoem.html' : 'fullfunc.php?xmlfile=uoem'; ?>
<h1>Secure Trade Currency Guide</h1>
<p>
	Clients from 7.0.45.65 on have a gold and a platinum box on each side of the secure trade window.
	This guide shows how to turn them on, and how to use the two system hooks that decide how much a character may offer and what happens to it.
</p>
<p>
	The reference for the hooks and the setting is in <a href="configfiles.<?=$ext?>#syshook.cfg">syshook.cfg</a> and <a href="configfiles.<?=$ext?>#servspecopt.cfg">servspecopt.cfg</a>.
</p>
<!-- toc -->
<ul class="guide-toc">
  <li><a href="#enable">Turning it on</a></li>
  <li><a href="#core">What the core does on its own</a>
    <ul>
      <li><a href="#accept">When both sides accept</a></li>
      <li><a href="#coins">Coins as items</a></li>
    </ul>
  </li>
  <li><a href="#hooks">Installing the hooks</a></li>
  <li><a href="#balance">TradeCurrencyBalance</a></li>
  <li><a href="#complete">OnTradeComplete</a>
    <ul>
      <li><a href="#fails">When the trade fails after the hook</a></li>
    </ul>
  </li>
  <li><a href="#examples">Example hooks</a>
    <ul>
      <li><a href="#bank">Money stored on the account</a></li>
      <li><a href="#platinum">Platinum only</a></li>
      <li><a href="#log">Logging trades</a></li>
      <li><a href="#limit">Refusing large trades</a></li>
    </ul>
  </li>
  <li><a href="#script">Making an offer from a script</a></li>
</ul>
<!-- /toc -->

<h2 id="enable">Turning it on</h2>
<p>
	Set this in <tt>config/servspecopt.cfg</tt>. The default is 0.
</p>
<div class="doc-guide-pre">
<pre>
EnableTradeCurrency=1
</pre></div>
<p>
	Gold works right away, without any script. Platinum stays at zero until both hooks below are installed. It is not an item, so the core cannot count it or hand it over.
</p>
<p>
	Clients older than 7.0.45.65 keep the trade window they know. A player with an old client can still trade with a player who has a new one, but <b>does not see the offered amounts</b>.
</p>

<h2 id="core">What the core does on its own</h2>
<ul>
	<li>Each player sees how much they may offer: the gold coins in their backpack.</li>
	<li>The amount a player types is sent to the other side. An amount above what the player may offer is lowered to that.</li>
	<li>Changing an offer takes back an accept either side has given.</li>
	<li>After an offer is lowered, an accept by the other side does not count for one second. This protects against a click that was meant for the higher amount.</li>
</ul>
<p>
	The client cannot be told to change its entry boxes. If the core lowers an amount, the box still shows what the player typed. The other side sees the real amount.
</p>

<h3 id="accept">When both sides accept</h3>
<p>
	Offered coins stay in the backpack until both sides have accepted. A cancelled trade therefore has no coins to give back. Once both sides have accepted, this happens:
</p>
<ol>
	<li>The core checks both offers again. If a player no longer has the amount, both accepts are taken back, both players get a message and the window stays open.</li>
	<li>The <tt>OnTradeComplete</tt> hook is called, if there is one.</li>
	<li>The items change hands.</li>
	<li>The core moves the gold, unless the hook has done that. Coins that do not fit into the backpack are placed at the character's feet.</li>
	<li>The window closes.</li>
</ol>

<h3 id="coins">Coins as items</h3>
<p>
	Players can still drop a pile of coins into the window like any other item. Those coins have left the backpack, so they no longer count towards what the player may offer in the gold box. To allow only the gold box, refuse coins in the <tt>CanTrade</tt> system hook.
</p>

<h2 id="hooks">Installing the hooks</h2>
<p>
	Add a <tt>syshook.cfg</tt> to a package. The script has to be in the same package.
</p>
<div class="doc-guide-pre">
<pre>
SystemHookScript tradecurrency
{
	TradeCurrencyBalance	TradeCurrencyBalanceHook
	OnTradeComplete		OnTradeCompleteHook
}
</pre></div>
<p>
	The first name on each line is the hook, the second is the exported function in <tt>tradecurrency.src</tt>. The <tt>program</tt> of the script runs at server start and has to return 1, or its hooks are not installed. Each hook can be installed only once per shard.
</p>

<h2 id="balance">TradeCurrencyBalance</h2>
<div class="doc-guide-pre">
<pre>
TradeCurrencyBalance( character )
</pre></div>
<p>
	Returns how much the character may offer, as a <tt>struct{ gold, platinum }</tt>.
</p>
<ul>
	<li>A member that is missing is left to the core: the gold coins in the backpack, and no platinum.</li>
	<li>Any other return value, such as 0 or an error, leaves both to the core.</li>
	<li>The members have to be numbers. Anything else counts as 0, also a number stored as a string. Convert it with <tt>CInt()</tt>.</li>
	<li>The highest amount is 2147483647.</li>
</ul>
<p>
	If the hook allows more gold than the coins in the backpack, <tt>OnTradeComplete</tt> has to move that gold.
</p>
<p>
	The hook is called often: when the window opens, when an offer changes, when the player picks up or drops an item during the trade, and when both sides have accepted. Keep it short and do not sleep in it. It is not called while <tt>EnableTradeCurrency</tt> is off.
</p>

<h2 id="complete">OnTradeComplete</h2>
<div class="doc-guide-pre">
<pre>
OnTradeComplete( character1, character2, offer1, offer2 )
</pre></div>
<p>
	Called when both sides have accepted, before anything changes hands. <tt>offer1</tt> is what <tt>character1</tt> offers and <tt>offer2</tt> is what <tt>character2</tt> offers, each as a <tt>struct{ gold, platinum }</tt>. <tt>character1</tt> is the one who accepted last, not the one who opened the window.
</p>
<p>
	The hook is called for every trade, also for one without currency and while <tt>EnableTradeCurrency</tt> is off. The return value decides what happens next:
</p>
<dl class="doc-defs">
	<dt>0</dt>
	<dd>The trade is cancelled and both sides get their items back.</dd>
	<dt>1</dt>
	<dd>The items change hands and the core moves the gold. This is also what happens without the hook. Any other number except 0 and 2 counts as 1.</dd>
	<dt>2</dt>
	<dd>The items change hands. The core does not move any gold, because the script has done it.</dd>
	<dt>anything else</dt>
	<dd>A value that is neither a number nor a boolean cancels the trade, and so does a script error. A hook that ends without a <tt>return</tt> cancels every trade.</dd>
</dl>
<p>
	The core never moves platinum, whatever the hook returns. The hook has to do that itself.
</p>

<h3 id="fails">When the trade fails after the hook</h3>
<p>
	In these cases the trade does not complete, although the hook has run:
</p>
<ul>
	<li>The hook returns 1, but the backpack holds fewer coins than offered. The trade is cancelled and the core logs an error.</li>
	<li>The hook changes an offer with <tt>SetTradeCurrencyOffer()</tt>. The window stays open and both sides have to accept again.</li>
	<li>The hook puts more items into the windows than fit. The trade is cancelled.</li>
	<li>The hook closes the window.</li>
</ul>
<p>
	The core does not undo what the hook has done. <b>Decide first whether the trade goes through, and move money only right before returning 1 or 2.</b>
</p>

<h2 id="examples">Example hooks</h2>
<p>
	Each example is a <tt>tradecurrency.src</tt> for the <tt>syshook.cfg</tt> above. If a script has only one of the two functions, remove the line of the other one from <tt>syshook.cfg</tt>.
</p>

<h3 id="bank">Money stored on the account</h3>
<p>
	This shard keeps gold and platinum as account properties instead of coins. The hook moves both and returns 2.
</p>
<div class="doc-guide-pre">
<pre>
use uo;

program Install()
  return 1;
endprogram

exported function TradeCurrencyBalanceHook( character )
  return struct{ gold := GetBalance( character, "gold" ),
                 platinum := GetBalance( character, "platinum" ) };
endfunction

exported function OnTradeCompleteHook( character1, character2, offer1, offer2 )
  MoveBalance( character1, character2, "gold", offer1.gold );
  MoveBalance( character1, character2, "platinum", offer1.platinum );
  MoveBalance( character2, character1, "gold", offer2.gold );
  MoveBalance( character2, character1, "platinum", offer2.platinum );
  return 2;
endfunction

// CInt() turns the error for a property that was never set into 0.
function GetBalance( character, kind )
  return CInt( character.acct.GetProp( kind ) );
endfunction

function MoveBalance( giver, receiver, kind, amount )
  if ( amount == 0 )
    return;
  endif
  giver.acct.SetProp( kind, GetBalance( giver, kind ) - amount );
  receiver.acct.SetProp( kind, GetBalance( receiver, kind ) + amount );
endfunction
</pre></div>

<h3 id="platinum">Platinum only</h3>
<p>
	Here gold is ordinary coins and platinum is a property of the character. The balance names only the platinum, and the hook returns 1 so that the core moves the gold.
</p>
<div class="doc-guide-pre">
<pre>
use uo;

program Install()
  return 1;
endprogram

exported function TradeCurrencyBalanceHook( character )
  return struct{ platinum := GetPlatinum( character ) };
endfunction

exported function OnTradeCompleteHook( character1, character2, offer1, offer2 )
  var moved := offer1.platinum - offer2.platinum;
  if ( moved != 0 )
    SetObjProperty( character1, "platinum", GetPlatinum( character1 ) - moved );
    SetObjProperty( character2, "platinum", GetPlatinum( character2 ) + moved );
  endif
  return 1;
endfunction

function GetPlatinum( character )
  return CInt( GetObjProperty( character, "platinum" ) );
endfunction
</pre></div>

<h3 id="log">Logging trades</h3>
<div class="doc-guide-pre">
<pre>
use os;

program Install()
  return 1;
endprogram

exported function OnTradeCompleteHook( character1, character2, offer1, offer2 )
  if ( offer1.gold || offer2.gold )
    SysLog( $"Trade: {character1.name} gives {offer1.gold} gold, {character2.name} gives {offer2.gold} gold" );
  endif
  return 1;
endfunction
</pre></div>

<h3 id="limit">Refusing large trades</h3>
<div class="doc-guide-pre">
<pre>
use uo;

const MAX_TRADE_GOLD := 100000;

program Install()
  return 1;
endprogram

exported function OnTradeCompleteHook( character1, character2, offer1, offer2 )
  if ( offer1.gold > MAX_TRADE_GOLD || offer2.gold > MAX_TRADE_GOLD )
    SendSysMessage( character1, "That is too much gold for one trade." );
    SendSysMessage( character2, "That is too much gold for one trade." );
    return 0;
  endif
  return 1;
endfunction
</pre></div>

<h2 id="script">Making an offer from a script</h2>
<p>
	Two functions of uo.em read and set the offer of a character that has a trade window open:
</p>
<ul>
	<li><a href="<?=$uoem?>#GetTradeCurrencyOffer">GetTradeCurrencyOffer( character )</a> returns the offer as a <tt>struct{ gold, platinum }</tt>.</li>
	<li><a href="<?=$uoem?>#SetTradeCurrencyOffer">SetTradeCurrencyOffer( character, gold, platinum )</a> sets it, with the same rules as an amount typed by the player. It returns 1 also if the amount was lowered, so read the offer back to see what was set. It returns an error while <tt>EnableTradeCurrency</tt> is off.</li>
</ul>
<p>
	This function sets up a sale that both players only have to accept. Both need a connected client, so it does not work for an NPC vendor.
</p>
<div class="doc-guide-pre">
<pre>
use uo;

function OfferDeal( seller, buyer, item, price )
  var res := SecureTradeWin( seller, buyer );
  if ( !res )
    return res;
  endif

  res := MoveItemToSecureTradeWin( item, seller );
  if ( res )
    res := SetTradeCurrencyOffer( buyer, price, 0 );
  endif
  if ( !res )
    CloseTradeWindow( seller );
    return res;
  endif

  // The offer is lower than the price if the buyer does not have enough gold.
  if ( GetTradeCurrencyOffer( buyer ).gold &lt; price )
    CloseTradeWindow( seller );
    return error{ errortext := "The buyer cannot pay the price." };
  endif
  return 1;
endfunction
</pre></div>
