#include "image_registration.h"
#include <string.h>

struct fit_workspace {
    uint16_t eligible[IMAGE_REGISTRATION_MAX_MATCHES];
    unsigned char best_mask[IMAGE_REGISTRATION_MAX_MATCHES];
    unsigned char mask[IMAGE_REGISTRATION_MAX_MATCHES];
    double normal[6][7], candidate[6], best[6];
};
typedef char check_workspace[sizeof(struct fit_workspace)<=IMAGE_REGISTRATION_WORKSPACE_BYTES?1:-1];
struct plane { double cx, cy, scale; };
static double magnitude(double value) { return value<0 ? -value:value; }
static uint32_t random_word(uint32_t *state)
{
    uint32_t x=*state; x^=x<<13; x^=x>>17; x^=x<<5; return *state=x;
}
static uint32_t squared_q16(double value)
{
    if(value>=65535.99998474121) return 0xffffffffu;
    return (uint32_t)(value*65536.+.5);
}
static int reject(struct image_registration_result *r,unsigned int status)
{
    r->status=status; return (int)status;
}
/* Center and normalize coordinates before normal equations. No pixel
 * coordinate or product is rounded to an integer during fitting. */
static void add_point(struct fit_workspace *w,const struct image_registration_match *m,
    const struct plane *p,unsigned int model)
{
    double x=(m->reference_x/65536.-p->cx)/p->scale;
    double y=(m->reference_y/65536.-p->cy)/p->scale;
    double u=(m->frame_x/65536.-p->cx)/p->scale;
    double v=(m->frame_y/65536.-p->cy)/p->scale;
    double row[2][6]={{0}};
    double target[2]; unsigned int a,b,k,n;
    if(model==IMAGE_REGISTRATION_SIMILARITY) {
        n=4;row[0][0]=x;row[0][1]=-y;row[0][2]=1;
        row[1][0]=y;row[1][1]=x;row[1][3]=1;
    } else {
        n=6;row[0][0]=x;row[0][1]=y;row[0][2]=1;
        row[1][3]=x;row[1][4]=y;row[1][5]=1;
    }
    target[0]=u;target[1]=v;
    for(k=0;k<2;k++) for(a=0;a<n;a++) {
        for(b=0;b<n;b++) w->normal[a][b]+=row[k][a]*row[k][b];
        w->normal[a][n]+=row[k][a]*target[k];
    }
}
static int solve(struct fit_workspace *w,const struct plane *p,unsigned int model,double out[6])
{
    unsigned int n=model==IMAGE_REGISTRATION_SIMILARITY?4:6,i,j,k,pivot;
    double values[6],a,b,c,d,tx,ty;
    for(i=0;i<n;i++) {
        pivot=i;
        for(j=i+1;j<n;j++) if(magnitude(w->normal[j][i])>magnitude(w->normal[pivot][i]))pivot=j;
        if(magnitude(w->normal[pivot][i])<1.e-10)return 0;
        if(pivot!=i)for(k=i;k<=n;k++) {
            double swap=w->normal[i][k];w->normal[i][k]=w->normal[pivot][k];w->normal[pivot][k]=swap;
        }
        {double divisor=w->normal[i][i];for(k=i;k<=n;k++)w->normal[i][k]/=divisor;}
        for(j=0;j<n;j++) if(j!=i) {
            double factor=w->normal[j][i];
            for(k=i;k<=n;k++)w->normal[j][k]-=factor*w->normal[i][k];
        }
    }
    for(i=0;i<n;i++)values[i]=w->normal[i][n];
    if(model==IMAGE_REGISTRATION_SIMILARITY) {
        a=d=values[0];c=values[1];b=-c;tx=values[2];ty=values[3];
    } else {a=values[0];b=values[1];tx=values[2];c=values[3];d=values[4];ty=values[5];}
    out[0]=a;out[1]=b;out[2]=c;out[3]=d;
    out[4]=tx*p->scale+p->cx-a*p->cx-b*p->cy;
    out[5]=ty*p->scale+p->cy-c*p->cx-d*p->cy;
    return 1;
}
static double residual(const struct image_registration_match *m,const double matrix[6])
{
    double x=m->reference_x/65536.,y=m->reference_y/65536.;
    double dx=matrix[0]*x+matrix[1]*y+matrix[4]-m->frame_x/65536.;
    double dy=matrix[2]*x+matrix[3]*y+matrix[5]-m->frame_y/65536.;
    return dx*dx+dy*dy;
}
static unsigned int score(const struct image_registration_match *matches,struct fit_workspace *w,
    unsigned int count,const double matrix[6],double threshold,double *sum)
{
    unsigned int i,accepted=0;*sum=0;
    for(i=0;i<count;i++) {
        double error=residual(matches+w->eligible[i],matrix);
        w->mask[i]=error<=threshold;
        if(w->mask[i]) {accepted++;*sum+=error;}
    }
    return accepted;
}
static int safe_transform(const double m[6],const struct image_registration_options *o,
    unsigned int width,unsigned int height)
{
    unsigned int i;
    double determinant=m[0]*m[3]-m[1]*m[2];
    double limit=o->max_corner_displacement/65536.;
    if(!(determinant>=o->min_determinant/65536. && determinant<=o->max_determinant/65536.))return 0;
    for(i=0;i<4;i++) {
        double x=(i&1)?width-1.:0,y=(i&2)?height-1.:0;
        double dx=(m[0]-1)*x+m[1]*y+m[4],dy=m[2]*x+(m[3]-1)*y+m[5];
        if(!(dx*dx+dy*dy<=limit*limit))return 0;
    }
    for(i=0;i<6;i++)if(!(m[i]>=-32768. && m[i]<=32767.99998474121))return 0;
    return 1;
}
int image_registration_fit(const struct image_registration_match *matches,uint32_t count,
    uint32_t width,uint32_t height,const struct image_registration_options *o,
    union image_registration_workspace *workspace,struct image_registration_result *r)
{
    struct fit_workspace *w;
    struct plane p;
    uint32_t i,j,n=0,needed,seed,attempt,best_count=0,accepted=0,cells=0;
    double threshold,best_sum=0,sum=0,maximum=0;
    int32_t published[6];
    if(!r)return IMAGE_REGISTRATION_INVALID_INPUT;
    memset(r,0,sizeof(*r));
    if(!matches || !o || !workspace || count>IMAGE_REGISTRATION_MAX_MATCHES ||
       width<2 || height<2 || width>16384 || height>16384 ||
       (o->model!=IMAGE_REGISTRATION_SIMILARITY && o->model!=IMAGE_REGISTRATION_AFFINE) ||
       !o->hypotheses || o->hypotheses>1024 || o->min_inliers<3 ||
       o->min_inliers>IMAGE_REGISTRATION_MAX_MATCHES || !o->min_inlier_fraction ||
       o->min_inlier_fraction>65536 || !o->inlier_error || !o->max_mean_squared_error ||
       o->min_occupied_cells>16 || o->min_span_x>65536 || o->min_span_y>65536 ||
       !o->min_determinant || o->max_determinant<o->min_determinant || !o->max_corner_displacement)
        return reject(r,IMAGE_REGISTRATION_INVALID_INPUT);
    w=(struct fit_workspace *)workspace->bytes;
    for(i=0;i<count;i++) {
        const struct image_registration_match *m=matches+i;
        if(m->flags & ~IMAGE_REGISTRATION_MATCH_VALID)return reject(r,IMAGE_REGISTRATION_INVALID_INPUT);
        if(!(m->flags&IMAGE_REGISTRATION_MATCH_VALID))continue;
        if(m->reference_x<0 || m->reference_y<0 || m->frame_x<0 || m->frame_y<0 ||
           (uint32_t)m->reference_x>(width-1)*65536u || (uint32_t)m->reference_y>(height-1)*65536u ||
           (uint32_t)m->frame_x>(width-1)*65536u || (uint32_t)m->frame_y>(height-1)*65536u)
            return reject(r,IMAGE_REGISTRATION_INVALID_INPUT);
        w->eligible[n++]=(uint16_t)i;
    }
    r->eligible=n;
    if(n<o->min_inliers)return reject(r,IMAGE_REGISTRATION_TOO_FEW_MATCHES);
    p.cx=(width-1)*.5;p.cy=(height-1)*.5;p.scale=width>height?width:height;
    needed=o->model==IMAGE_REGISTRATION_SIMILARITY?2:3;
    threshold=o->inlier_error/65536.;threshold*=threshold;
    seed=o->seed?o->seed:0x72656731u;
    for(attempt=0;attempt<o->hypotheses;attempt++) {
        unsigned int selected[3];
        memset(w->normal,0,sizeof(w->normal));
        for(j=0;j<needed;j++) {
            unsigned int first=0,last=0;
            selected[j]=random_word(&seed)%(n-j);
            if(j) {
                first=last=selected[0];
                if(j==2) {if(selected[1]<first)first=selected[1];else last=selected[1];}
                if(selected[j]>=first)selected[j]++;
                if(j==2 && selected[j]>=last)selected[j]++;
            }
            add_point(w,matches+w->eligible[selected[j]],&p,o->model);
        }
        if(!solve(w,&p,o->model,w->candidate))continue;
        accepted=score(matches,w,n,w->candidate,threshold,&sum);
        if(accepted>best_count || (accepted==best_count && sum<best_sum)) {
            best_count=accepted;best_sum=sum;
            memcpy(w->best,w->candidate,sizeof(w->best));memcpy(w->best_mask,w->mask,n);
        }
    }
    if(!best_count)return reject(r,IMAGE_REGISTRATION_DEGENERATE);
    r->inliers=best_count;
    if(best_count<o->min_inliers || best_count*65536u<n*o->min_inlier_fraction)
        return reject(r,IMAGE_REGISTRATION_NO_CONSENSUS);
    /* Refine and reclassify three times, retaining fractional observations. */
    for(attempt=0;attempt<3;attempt++) {
        memset(w->normal,0,sizeof(w->normal));
        for(i=0;i<n;i++)if(w->best_mask[i])add_point(w,matches+w->eligible[i],&p,o->model);
        if(!solve(w,&p,o->model,w->best))return reject(r,IMAGE_REGISTRATION_DEGENERATE);
        accepted=score(matches,w,n,w->best,threshold,&sum);
        memcpy(w->best_mask,w->mask,n);
        if(accepted<o->min_inliers || accepted*65536u<n*o->min_inlier_fraction)
            return reject(r,IMAGE_REGISTRATION_NO_CONSENSUS);
    }
    if(!safe_transform(w->best,o,width,height))return reject(r,IMAGE_REGISTRATION_UNSAFE_TRANSFORM);
    /* Validate the published Q16 transform, rather than only its double fit. */
    for(i=0;i<6;i++) {
        double value=w->best[i]*65536.;
        published[i]=(int32_t)(value>=0?value+.5:value-.5);
        w->best[i]=published[i]/65536.;
    }
    accepted=score(matches,w,n,w->best,threshold,&sum);r->inliers=accepted;
    if(accepted<o->min_inliers || accepted*65536u<n*o->min_inlier_fraction)
        return reject(r,IMAGE_REGISTRATION_NO_CONSENSUS);
    if(!safe_transform(w->best,o,width,height))return reject(r,IMAGE_REGISTRATION_UNSAFE_TRANSFORM);
    r->min_x=r->min_y=INT32_MAX;
    for(i=0;i<n;i++)if(w->mask[i]) {
        const struct image_registration_match *m=matches+w->eligible[i];
        unsigned int column=(uint32_t)(m->reference_x/65536)*4/width;
        unsigned int row=(uint32_t)(m->reference_y/65536)*4/height;
        double error=residual(m,w->best);
        cells|=1u<<(row*4+column);if(error>maximum)maximum=error;
        if(m->reference_x<r->min_x)r->min_x=m->reference_x;
        if(m->reference_x>r->max_x)r->max_x=m->reference_x;
        if(m->reference_y<r->min_y)r->min_y=m->reference_y;
        if(m->reference_y>r->max_y)r->max_y=m->reference_y;
    }
    for(i=0;i<16;i++)if(cells&(1u<<i))r->occupied_cells++;
    r->mean_squared_error=squared_q16(sum/accepted);r->max_squared_error=squared_q16(maximum);
    if(r->occupied_cells<o->min_occupied_cells ||
       (double)(r->max_x-r->min_x)<(width-1.)*o->min_span_x ||
       (double)(r->max_y-r->min_y)<(height-1.)*o->min_span_y)
        return reject(r,IMAGE_REGISTRATION_POOR_COVERAGE);
    if(sum/accepted>o->max_mean_squared_error/65536.)
        return reject(r,IMAGE_REGISTRATION_EXCESS_RESIDUAL);
    memcpy(r->matrix,published,sizeof(published));return IMAGE_REGISTRATION_OK;
}
