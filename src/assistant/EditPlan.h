// An edit of the whole video as an AI writes it down, and what becomes of it: ordinary sections, keyframes and titles.
#pragma once

#include "project/Project.h"

#include <QJsonObject>
#include <optional>

namespace e360 {

struct EditPlan {
    struct Key {
        double time = 0;  // seconds of the clip
        double pan = 0, tilt = 0, roll = 0, fov = 90;
        QString look;  // flat, wide, planet or ball
        Ease ease = Ease::Smooth;
    };
    struct Part {
        bool fromSection = false;  // or from a clip
        int number = 1;            // which one, from 1
        double start = 0, end = 0;  // seconds of the clip
        double speed = 1, speedAtEnd = 1;
        std::vector<Key> keys;     // empty keeps the view there is
        Blend entrance = Blend::None;
        double entranceSeconds = 1;
        double volume = 1;
        std::vector<std::pair<QString, double>> adjust;  // names of settings, see kAdjustments
    };
    struct Words {
        int part = 1;       // from 1
        double at = 0, seconds = 3;  // since that part begins, in the finished video
        QString text, place;
        double size = 8;
    };
    QString name, summary, leftOut;
    std::vector<Part> parts;
    bool keepTitles = true;
    std::vector<Words> titles;  // new ones
    double fadeOut = 0;
    int captions = -1;  // 0 off, 1 on, -1 as they are
};

// What an answer has to look like: { answer, edits: [plan] }.
QJsonObject editSchema();
// How to read the footage and write a plan.
QString editRules();
EditPlan readPlan(const QJsonObject& plan);
QStringList adjustmentsOf(const Section& section);  // colours and effects it has, as a plan would say them

// The sections it makes out of `from`, a state of the project, and for each the section it came from, or -1. Times outside
// the footage are put right; parts that make no sense are left out. The project isn't changed.
struct PlannedTimeline {
    std::vector<Section> sections;
    std::vector<int> origin;
    std::vector<int> part;  // of the plan, from 1
};
PlannedTimeline sectionsOf(const EditPlan& plan, const Project& project, const ProjectState& from);
// Makes it the video, as one change. False while a clip is opening, or when nothing of it can be used.
bool applyPlan(const EditPlan& plan, Project& project, const ProjectState& from);

}  // namespace e360
