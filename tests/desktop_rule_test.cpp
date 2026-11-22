#include "desktop_rule.h"
#include "desktop_monitor.h"

#include <iostream>

int main() {
    desktop::DesktopBaseline baseline;
    desktop::Catalog catalog;
    catalog.items = {{L"Existing", L"C:\\Desktop\\existing.pdf", true},
                     {L"Directory", L"C:\\Desktop\\folder.pdf", false}};
    const bool ignoredExisting = baseline.FindNewFiles(catalog).empty();
    catalog.items[0].reference = L"C:\\DESKTOP\\Existing.pdf";
    catalog.items.push_back({L"New", L"C:\\Desktop\\new.pdf", true});
    const auto added = baseline.FindNewFiles(catalog);
    const bool foundNewOnly = added.size() == 1 && added.front()->name == L"New" &&
                              baseline.FindNewFiles(catalog).empty();
    const auto both = desktop::ParseRule(L" PDF, *.png；.pdf ", L" 方案 ");
    const auto name = desktop::ParseRule(L"", L"report");
    const auto archive = desktop::ParseRule(L"tar.gz", L"");
    const auto empty = desktop::ParseRule(L" ， ", L" ");
    const auto regex = desktop::ParseRule(L"pdf", L"regex:^(项目|报告)-[0-9]+$");
    const auto starts = desktop::ParseRule(L"", L"starts:Work");
    const auto ends = desktop::ParseRule(L"", L"ends:final");
    const auto path = desktop::ParseRule(L"", L"path:Projects");
    const auto metadata = desktop::ParseRule(L"pdf|size=10|days=7", L"");
    if (!metadata || metadata->minimumBytes != 10 * 1024 * 1024 || metadata->recentDays != 7 ||
        desktop::ParseRule(L"pdf|days=36501", L"") || desktop::ParseRule(L"pdf|size=no", L"")) {
        std::cerr << "Metadata rule parsing failed.\n";
        return 1;
    }
    if (!regex || !regex->Matches(L"报告-123", L"report.pdf", true) ||
        regex->Matches(L"其他-123", L"report.pdf", true) || desktop::ParseRule(L"", L"regex:[") ||
        !starts || !starts->Matches(L"working", L"work", true) ||
        !ends || !ends->Matches(L"proposal FINAL", L"test", true) ||
        !path || !path->Matches(L"test", L"C:\\Projects\\test", true)) {
        std::cerr << "Extended name rules failed.\n";
        return 1;
    }
    if (!ignoredExisting || !foundNewOnly || !both || both->suffixes.size() != 2 ||
        !both->Matches(L"桌面方案", L"C:\\桌面\\français.PdF", true) ||
        !both->Matches(L"方案截图", L"picture.PNG", true) ||
        both->Matches(L"桌面方案", L"folder.PDF", false) ||
        both->Matches(L"桌面方案", L"plan.PDF.tmp", true) ||
        both->Matches(L"桌面方案", L".PDF", true) ||
        both->Matches(L"其他文档", L"plan.PDF", true) ||
        !name || !name->Matches(L"Reports", L"C:\\Desktop\\Reports", false) ||
        !archive || !archive->Matches(L"Backup", L"backup.TAR.GZ", true) ||
        archive->Matches(L"Backup", L"backup.GZ", true) ||
        !empty || empty->Matches(L"Desktop", L"C:\\Desktop", false) ||
        desktop::ParseRule(L"pdf, *.?", L"") ||
        desktop::ParseRule(L"..pdf", L"") ||
        desktop::ParseRule(L"ps1\\pdf", L"")) {
        std::cerr << "Desktop rule normalization or matching failed.\n";
        return 1;
    }
    return 0;
}
