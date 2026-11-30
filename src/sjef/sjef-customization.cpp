#include "sjef-backend.h"
#include "sjef.h"
#include "util/Locker.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <pugixml.hpp>
#include <regex>
namespace fs = std::filesystem;

///> @private
struct sjef::pugi_xml_document : public pugi::xml_document {
};

// Functions for sjef that allow it to recognize stuff that occurs in particular applications
std::string sjef::Project::input_from_output(bool sync) const {
    std::string result;
    sjef::pugi_xml_document outxml;
    outxml.load_string(xml().c_str());

    if (m_project_suffix == "molpro") {
        // look for Molpro input in Molpro output
        for (const auto &node: outxml.select_nodes("/molpro/job/input/p"))
            result += std::string{node.node().child_value()} + "\n";
        while (result.back() == '\n')
            result.pop_back();
    }

    return result;
}

sjef::status sjef::Project::status_from_output() const {
    if (m_project_suffix == "molpro") {
        // A job that is recorded as completed but left no output xml at all (eg the process was
        // killed or failed to start) has not really completed; reporting it as such would make
        // callers trust a result that does not exist, and stop run_needed() relying on the status.
        if (status() == sjef::status::completed && !std::filesystem::exists(filename("xml", "", 0)))
            return sjef::status::failed;
        sjef::pugi_xml_document outxml;
        outxml.load_string(xml().c_str());
        // Molpro reports a warning as <error type="Warning" .../>; only a real error (any other type,
        // or none) means that the job has failed.
        if (!outxml.select_nodes("//error[translate(@type, 'WARNING', 'warning') != 'warning']").empty())
            return sjef::status::failed;
    }
    return status();
}

int sjef::Project::local_pid_from_output() const {
    if (m_project_suffix == "molpro") {
        sjef::pugi_xml_document outxml;
        outxml.load_string(xml().c_str());
        for (const auto &node: outxml.select_nodes("//platform"))
            return node.node().attribute("pid").as_int();
    }
    return -1;
}

std::string sjef::Project::referenced_file_contents(const std::string &line) const {
    // TODO full robust implementation for Molpro geometry= and include
    auto pos = line.find("geometry=");
    if ((pos != std::string::npos) && (line[pos + 9] != '{') && (line.find_last_not_of(" \n\r\t") > 8)) {
        auto fn = filename("", line.substr(pos + 9));
        std::ifstream s2(fn);
        auto g = std::string(std::istreambuf_iterator<char>(s2), std::istreambuf_iterator<char>());
        if (not g.empty()) {
            g.erase(g.end() - 1, g.end());
            return g;
        }
    }
    return line;
}

void sjef::Project::rewrite_input_file(const std::string &input_file_name, const std::string &old_name) {
}

void sjef::Project::custom_initialisation() {
    if (m_project_suffix == "molpro") {
        auto molprorc = filename("rc", "molpro");
        auto lockfile = molprorc;
        lockfile.replace_filename(".molpro.rc.lock");
        sjef::util::Locker source_lock(lockfile);
        auto lock = source_lock.bolt();
        if (not std::filesystem::exists(molprorc)) {
            std::ofstream s(molprorc);
            s << "--xml-output --no-backup";
        }
    }
}

void sjef::Project::custom_run_preface() {
    if (m_project_suffix == "molpro") {
        m_run_directory_ignore.insert(name() + ".pqb");
    }
}

sjef::Backend sjef::default_backend(const std::string &project_suffix) {
    if (project_suffix == "molpro") {
#ifdef WIN32
        //    auto command = std::string{"'C:/Program Files/Molpro/bin/program_molpro'"};
        auto command = std::string{
            "mpiexec {-n %n:1!MPI size} program_molpro {-M %M!Total memory} {-m %m!Process memory} {-G %G!GA memory}"
        };
#else
        auto command = std::string{"molpro"};
#endif
        return Backend(Backend::local(), "local", "localhost", "${PWD}",
                       command + " {-n %n!MPI size} {-M %M!Total memory} {-m %m!Process memory} {-G %G!GA memory}"
        );
    } else
        return Backend(Backend::local(), "local");
}
