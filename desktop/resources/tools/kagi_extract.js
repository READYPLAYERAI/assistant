// Extracts Kagi search results as a JSON string. Kagi hashes its CSS class
// prefixes (e.g. "_0_") on each deploy, but the stable suffixes
// (__sri_title_link, __sri-desc) survive. Ported from pi's web-search skill.
(function () {
    var items = [];
    var titleLinks = document.querySelectorAll('[class*="__sri_title_link"]');
    for (var i = 0; i < titleLinks.length; i++) {
        var link = titleLinks[i];
        var href = link.href;
        if (!href || href.indexOf("kagi.com") !== -1) continue;
        var title = (link.textContent || "").trim();
        if (title.length < 3) continue;

        var sri = link;
        for (var j = 0; j < 5; j++) {
            if (sri.parentElement) sri = sri.parentElement;
            if (sri.className && String(sri.className).indexOf("_SRI") !== -1) break;
        }

        var descEl = sri.querySelector('[class*="__sri-desc"]')
            || sri.querySelector('[class*="__srgi-desc"]');
        var snippet = descEl && descEl.textContent
            ? descEl.textContent.trim().substring(0, 300) : "";
        items.push({ title: title, link: href, snippet: snippet });
    }

    if (items.length === 0) {
        var sriEls = document.querySelectorAll('[class*="_SRI"]');
        for (var k = 0; k < sriEls.length; k++) {
            var sriEl = sriEls[k];
            var linkEl = sriEl.querySelector('a[href^="http"]');
            if (!linkEl || linkEl.href.indexOf("kagi.com") !== -1) continue;
            var t = (linkEl.textContent || "").trim();
            if (t.length < 3) continue;
            var d = sriEl.querySelector('[class*="__sri-desc"]')
                || sriEl.querySelector('[class*="__srgi-desc"]');
            items.push({
                title: t,
                link: linkEl.href,
                snippet: d && d.textContent ? d.textContent.trim().substring(0, 300) : ""
            });
        }
    }

    return JSON.stringify(items);
})()
