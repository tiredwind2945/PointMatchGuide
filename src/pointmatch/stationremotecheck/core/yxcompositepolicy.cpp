#include "yxcompositepolicy.h"
#include <QRegularExpression>
#include <QSet>
#include <functional>

namespace {
// 支持布尔域内的 !、&/&&、|/||、=/==/!=；拒绝算术、隐式转换和函数。
class BooleanRule
{
public:
    BooleanRule(QString text, std::function<bool(const QString&)> resolve, QString& error)
        : m_text(std::move(text)), m_resolve(std::move(resolve)), m_error(error) {}
    bool evaluate() {
        if(m_text.size()>4096){m_error=QStringLiteral("合成公式超过 4096 字符。");return false;}
        const bool value=parseOr();space();if(m_pos!=m_text.size())fail();return value;
    }
private:
    void space(){while(m_pos<m_text.size() && m_text[m_pos].isSpace())++m_pos;}
    bool take(const QString& token){space();if(m_text.mid(m_pos,token.size())!=token)return false;m_pos+=token.size();return true;}
    void fail(){if(m_error.isEmpty())m_error=QStringLiteral("公式位置 %1 无法按支持的布尔规则求值。").arg(m_pos+1);}
    bool parseOr(){bool v=parseAnd();while(take("||") || take("|")){const bool r=parseAnd();v=v||r;}return v;}
    bool parseAnd(){bool v=parseEqual();while(take("&&") || take("&")){const bool r=parseEqual();v=v&&r;}return v;}
    bool parseEqual(){const bool v=atom();
        if(take("!=")){const bool r=atom();return v!=r;}if(take("==") || take("=")){const bool r=atom();return v==r;}return v;}
    bool atom(){
        if(++m_depth>32){fail();--m_depth;return false;}
        bool value=false;
        if(take("!"))value=!atom();
        else if(take("(")){value=parseOr();if(!take(")"))fail();}
        else {
            space();const int begin=m_pos;
            while(m_pos<m_text.size() && (m_text[m_pos].isLetterOrNumber() || m_text[m_pos]=='_'))++m_pos;
            const auto token=m_text.mid(begin,m_pos-begin).toUpper();
            if(token=="0" || token=="1")value=token=="1";
            else if(QRegularExpression("^[A-Z_][A-Z0-9_]*$").match(token).hasMatch())value=m_resolve(token);
            else fail();
        }
        --m_depth;return value;
    }
    QString m_text;std::function<bool(const QString&)> m_resolve;QString& m_error;int m_pos=0,m_depth=0;
};
}
QVariantList YxCompositePolicy::stages(const QVariantMap& definition,QString* error)
{
    QString problem;const auto inputs=definition.value("inputs").toList();const auto expressions=definition.value("expressions").toMap();
    const auto root=definition.value("root").toString().toUpper();
    if(definition.contains("inverted") && definition.value("inverted").metaType().id()!=QMetaType::Bool) {
        if(error)*error=QStringLiteral("合成输出取反标志必须为布尔值。");return {};
    }
    const bool inverted=definition.value("inverted").toBool();
    QSet<QString> aliases,references;
    if(inputs.size()<2 || inputs.size()>6 || !expressions.contains(root))problem=QStringLiteral("合成策略要求 2～6 个布尔输入及完整根公式。");
    for(const auto& v:inputs){const auto p=v.toMap();const auto alias=p.value("alias").toString().toUpper(),ref=p.value("reference").toString();
        if(!QRegularExpression("^[A-Z_][A-Z0-9_]*$").match(alias).hasMatch() || ref.isEmpty() || aliases.contains(alias) || references.contains(ref) || expressions.contains(alias))
            problem=QStringLiteral("合成参与量存在空引用、重复或歧义别名。");
        aliases.insert(alias);references.insert(ref);
    }
    if(!problem.isEmpty()){if(error)*error=problem;return {};}
    QVariantList out;QVariantList prior;
    const int count=1<<inputs.size();
    for(int row=0;row<=count && problem.isEmpty();++row){
        const int bits=row==count?0:row^(row>>1);QVariantList values,writes;QHash<QString,bool> known;QSet<QString> visiting;
        for(int i=0;i<inputs.size();++i){const bool value=(bits&(1<<i))!=0;values.append(value);const auto p=inputs[i].toMap();known[p.value("alias").toString().toUpper()]=value;
            if(prior.isEmpty() || prior[i].toBool()!=value)writes.append(QVariantMap{{"reference",p.value("reference")},{"value",value}});
        }
        std::function<bool(const QString&)> resolve=[&](const QString& name)->bool{
            if(known.contains(name))return known.value(name);
            if(!expressions.contains(name) || visiting.contains(name) || visiting.size()>=32){problem=QStringLiteral("合成公式包含未知、循环或过深依赖：%1").arg(name);return false;}
            visiting.insert(name);BooleanRule rule(expressions.value(name).toString(),resolve,problem);const bool value=rule.evaluate();visiting.remove(name);known[name]=value;return value;
        };
        const bool formulaValue=resolve(root);
        const bool expected=formulaValue!=inverted;
        out.append(QVariantMap{{"values",values},{"expected",expected},{"formulaValue",formulaValue},{"writes",writes}});prior=values;
    }
    if(error)*error=problem;return problem.isEmpty()?out:QVariantList{};
}
